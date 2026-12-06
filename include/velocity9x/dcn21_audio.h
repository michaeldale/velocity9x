/*
 * DisplayPort audio on AMD DCN 2.1 (Renoir/Cezanne): the register
 * operations, as data.
 *
 * docs\plans\display-audio-hdmi-dp.md Phase 6 and Phase 7 of
 * docs\plans\ati-renoir-cezanne-gfx9.md. The sequence is the one measured
 * on M-VEYK4N (docs\decisions\2026-12-06-cezanne-dp-audio-afmt-memory-
 * power.md, V9XRNAE `on 3 mempwr`): Linux's dcn10_init_hw powering the
 * AFMT memories (DIO_MEM_PWR_CTRL = 0), then Linux's DP audio enable for
 * one stream in dce110_hwseq.c's order: dce_aud_wall_dto_setup,
 * enc1_se_audio_setup, dce_aud_az_configure's speaker word,
 * enc2_stream_encoder_dp_set_stream_attribute's SDP splitting,
 * dce_aud_az_enable, enc1_se_dp_audio_enable and audio_mute_control(false).
 * Building the list is pure C with host tests; the 16-bit side
 * (src\chipsets\ati\soc15\cezanne_audio16.c) reads the encoder state,
 * asks for the list and applies it.
 *
 * Offsets are BAR5 byte offsets: Linux v6.12 dcn_2_1_0_offset.h register
 * indices plus renoir_ip_offset.h's DCN_BASE segment (12h, C0h, 34C0h),
 * times four. No AMD register guide covers DCN; every value is Linux's
 * and was measured on M-VEYK4N only.
 */
#ifndef VELOCITY9X_DCN21_AUDIO_H
#define VELOCITY9X_DCN21_AUDIO_H

#include "velocity9x/types.h"
#include "velocity9x/leaf16.h"

/* Five DIG encoders (DIG0-4), each block 400h after the last. */
#define V9X_DCN21_ENCODER_COUNT     5u
#define V9X_DCN21_NO_ENCODER        V9X_DCN21_ENCODER_COUNT
#define V9X_DCN21_ENCODER_STRIDE    0x400ul
/* The same as a shift: a 32-bit multiply in 16-bit code calls a runtime
 * helper in _TEXT, which LEAFCODE may not reach. */
#define V9X_DCN21_ENCODER_SHIFT     10

/* Endpoints the HD Audio function exposes as connected digital pins
 * (codec 1002:AA01 pins 03h, 05h, 07h, 09h = endpoints 0-3; WDMHDA and
 * Linux both stream only to those). */
#define V9X_DCN21_ENDPOINT_COUNT    4u

/* Registers read before building, encoder 0's (encoder n is n * 400h on). */
#define V9X_DCN21_DIG_BE_CNTL       0x155bcul
#define V9X_DCN21_DIG_BE_EN_CNTL    0x155c0ul
#define V9X_DCN21_DP_VID_STREAM_CNTL 0x15730ul
#define V9X_DCN21_DIG_MODE_MASK     0x00070000ul  /* 0: DP SST */
#define V9X_DCN21_DIG_ENABLE        0x00000001ul
#define V9X_DCN21_VID_STREAM_ENABLE 0x00000001ul

/* The codec's vendor and device id as the display block reports it
 * (AZALIA_F0_CODEC_ROOT_PARAMETER_VENDOR_AND_DEVICE_ID): the identity
 * check before anything is written. */
#define V9X_DCN21_CODEC_ID_REG      0x0e318ul
#define V9X_DCN21_CODEC_ID          0x1002aa01ul

/* Endpoint n's index register (data at +4), AZF0ENDPOINT0's at E118h and
 * each next one 18h on. */
#define V9X_DCN21_ENDPOINT_INDEX0   0x0e118ul
#define V9X_DCN21_ENDPOINT_STRIDE   0x18ul  /* 16 + 8, built by shifts */
#define V9X_DCN21_ENDPOINT_DATA     4ul

/* An operation: one 32-bit read-modify-write, (old AND keep) OR set. A
 * direct one when index is V9X_DCN21_DIRECT; otherwise offset is an
 * endpoint's index register, index goes there first and the data
 * register at offset + 4 takes the read-modify-write. */
#define V9X_DCN21_DIRECT            0xfffffffful

struct v9x_dcn21_audio_op {
    v9x_u32 offset;
    v9x_u32 index;
    v9x_u32 keep;
    v9x_u32 set;
};

#define V9X_DCN21_AUDIO_OP_MAX      24u

/* The encoder carrying the picture over DP SST: enabled, in DP SST mode,
 * its video stream on. V9X_DCN21_NO_ENCODER when none or more than one
 * is, so audio is left alone rather than put on a guessed encoder.
 * Arrays of V9X_DCN21_ENCODER_COUNT values as read. */
v9x_u16 V9X_LEAF_FAR v9x_dcn21_audio_pick_encoder(const v9x_u32 *be_cntl,
                                                  const v9x_u32 *be_en_cntl,
                                                  const v9x_u32 *vid_stream);

/*
 * The operations that turn DP audio on for encoder, fed by the endpoint
 * of the same number (Linux's find_first_free_audio takes the audio
 * instance equal to the stream encoder's engine id; M-VEYK4N pairs DIG3
 * with endpoint 3). Returns the number of operations written to ops (at
 * most V9X_DCN21_AUDIO_OP_MAX), 0 for an encoder with no endpoint.
 */
v9x_u16 V9X_LEAF_FAR v9x_dcn21_audio_build(v9x_u16 encoder,
                                           struct v9x_dcn21_audio_op *ops);

#endif
