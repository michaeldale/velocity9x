/*
 * DisplayPort audio on the Cezanne row after each mode set, in LEAFCODE
 * (leaf16.h), and the family's after_mode_set dispatch.
 *
 * Phase 7 of docs\plans\ati-renoir-cezanne-gfx9.md. ReBIOS's mode set
 * drives DP with video only: the AFMT memories forced off, the audio DTO,
 * packets and endpoint off, so an HD Audio driver (WDMHDA) plays into
 * silence. The list that fixes it was measured on M-VEYK4N
 * (docs\decisions\2026-12-06-cezanne-dp-audio-afmt-memory-power.md) and is
 * dcn21_audio.c's, host-tested; this file reads what it needs and applies
 * it after every mode set (V9X_HW16_OPS.after_mode_set, both enable16.c
 * paths), only when:
 *
 *   - the row is the Cezanne (1002:1638);
 *   - BAR5 maps (V9xDcnAudioMap) and the display block reports the
 *     1002:AA01 codec through it, so the window is this chip's;
 *   - exactly one DIG encoder carries the picture over DP SST, and it has
 *     an endpoint the HD Audio function exposes (DIG0-3).
 *
 * Anything else leaves the hardware as the VBIOS set it and says why in
 * DisplayAudio= (cezanne_hw16.c's diagnostics). The writes go one 32-bit
 * read-modify-write each through the Evergreen hook's selector helpers in
 * runtime.asm, which describe a 128 KiB window, as BAR5's audio registers
 * need. Every other row of the family goes to the DCE4 hook unchanged.
 * Calls nothing in _TEXT.
 */
#include "velocity9x/hw16.h"
#include "velocity9x/leaf16.h"
#include "velocity9x/dcn21_audio.h"

/* runtime.asm, ati family only. */
extern unsigned long __far __pascal V9xDcnAudioMap(void);
extern unsigned short __far __pascal V9xEgAudioSelector(
    unsigned long linear_base);
extern unsigned long __far __pascal V9xEgAudioRmw(
    unsigned long offset, unsigned long keep, unsigned long set);

/* eg_audio16.c: the DCE4 rows' hook. */
void V9X_LEAF_FAR v9x_eg_audio_after_mode_set(const V9X_HW16_DEVICE *device);
/* dce_fit16.c: the border of a mode the BIOS scales. */
const char * V9X_LEAF_FAR v9x_dce_fit_after_mode_set(
    const V9X_HW16_DEVICE *device);

/* cezanne_palette16.c: out of 256 colours, if the last mode was. */
void V9X_LEAF_FAR v9x_cezanne_palette_mode_set(void);

#define V9X_CEZANNE_VENDOR        0x1002u
#define V9X_CEZANNE_DEVICE        0x1638u
#define V9X_DCN21_KEEP_ALL        0xfffffffful

static struct v9x_dcn21_audio_op v9x_dcn21_ops[V9X_DCN21_AUDIO_OP_MAX];

/* DisplayAudio=: the last outcome, and for "on" the encoder. */
static const char *v9x_dcn21_outcome = "not-run";
static char v9x_dcn21_text[8] = "on dig?";

static unsigned long v9x_dcn21_read(unsigned long offset)
{
    return V9xEgAudioRmw(offset, V9X_DCN21_KEEP_ALL, 0ul);
}

/* One operation: direct, or through an endpoint's index/data pair with
 * the index register put back as found. */
static void v9x_dcn21_apply(const struct v9x_dcn21_audio_op *op)
{
    unsigned long saved;

    if (op->index == V9X_DCN21_DIRECT) {
        (void)V9xEgAudioRmw(op->offset, op->keep, op->set);
        return;
    }
    saved = v9x_dcn21_read(op->offset);
    (void)V9xEgAudioRmw(op->offset, 0ul, op->index);
    (void)V9xEgAudioRmw(op->offset + V9X_DCN21_ENDPOINT_DATA, op->keep,
                        op->set);
    (void)V9xEgAudioRmw(op->offset, 0ul, saved);
}

static void v9x_dcn21_audio_after_mode_set(void)
{
    unsigned long linear;
    unsigned long be_cntl[V9X_DCN21_ENCODER_COUNT];
    unsigned long be_en[V9X_DCN21_ENCODER_COUNT];
    unsigned long vid[V9X_DCN21_ENCODER_COUNT];
    unsigned long base;
    unsigned short encoder;
    unsigned short count;
    unsigned short index;

    linear = V9xDcnAudioMap();
    if (linear == 0ul || V9xEgAudioSelector(linear) == 0u) {
        v9x_dcn21_outcome = "map-refused";
        return;
    }
    if (v9x_dcn21_read(V9X_DCN21_CODEC_ID_REG) != V9X_DCN21_CODEC_ID) {
        v9x_dcn21_outcome = "no-codec";
        return;
    }

    for (index = 0u; index < V9X_DCN21_ENCODER_COUNT; ++index) {
        base = (unsigned long)index << V9X_DCN21_ENCODER_SHIFT;
        be_cntl[index] = v9x_dcn21_read(V9X_DCN21_DIG_BE_CNTL + base);
        be_en[index] = v9x_dcn21_read(V9X_DCN21_DIG_BE_EN_CNTL + base);
        vid[index] = v9x_dcn21_read(V9X_DCN21_DP_VID_STREAM_CNTL + base);
    }
    encoder = v9x_dcn21_audio_pick_encoder(be_cntl, be_en, vid);
    if (encoder == V9X_DCN21_NO_ENCODER) {
        v9x_dcn21_outcome = "no-single-dp";
        return;
    }
    count = v9x_dcn21_audio_build(encoder, v9x_dcn21_ops);
    if (count == 0u) {
        v9x_dcn21_outcome = "no-endpoint";
        return;
    }
    for (index = 0u; index < count; ++index) {
        v9x_dcn21_apply(&v9x_dcn21_ops[index]);
    }
    v9x_dcn21_text[6] = (char)('0' + encoder);
    v9x_dcn21_outcome = v9x_dcn21_text;
}

/* ati_gamma16.c. */
extern void V9X_LEAF_FAR v9x_ati_small_after_mode_set(
    const V9X_HW16_DEVICE *device);

/* The ati family's after_mode_set: the Cezanne row here, every other row
 * to the DCE4 hook, which picks its own rows. */
void V9X_LEAF_FAR v9x_ati_audio_after_mode_set(const V9X_HW16_DEVICE *device)
{
    if (device != 0 && device->vendor_id == V9X_CEZANNE_VENDOR &&
        device->device_id == V9X_CEZANNE_DEVICE) {
        v9x_cezanne_palette_mode_set();
        v9x_ati_small_after_mode_set(device);
        v9x_dcn21_audio_after_mode_set();
        return;
    }
    v9x_eg_audio_after_mode_set(device);
    v9x_ati_small_after_mode_set(device);
    /* Nothing but where the BIOS is patched for a 4K monitor. */
    (void)v9x_dce_fit_after_mode_set(device);
}

/* For cezanne_hw16.c's diagnostics (DisplayAudio=). */
const char * V9X_LEAF_FAR v9x_dcn21_audio_state(void)
{
    return v9x_dcn21_outcome;
}
