/*
 * DCN 2.1 DP audio register list (dcn21_audio.c).
 *
 * Expected values are V9XRNAE `on 3 mempwr` on M-VEYK4N, boot 57
 * (docs\probe\2026-12-02-cezanne-audio-m-veyk4n\V9XRNAE-b57-mempwr-only.INI),
 * the run after which the owner heard the 440 Hz tone clearly
 * (docs\decisions\2026-12-06-cezanne-dp-audio-afmt-memory-power.md):
 * each operation applied to the value read before it must give the value
 * read after it, except the two self-clearing update strobes.
 */
#include <stdio.h>

#include "velocity9x/dcn21_audio.h"

static unsigned int dcn21_failures = 0u;

#define DCNCHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #expression); \
        ++dcn21_failures; \
    } \
} while (0)

#define MEASURED_COUNT 22u

/* Per operation: register (index register for an endpoint operation),
 * index or V9X_DCN21_DIRECT, value before, value after. */
static const v9x_u32 measured[MEASURED_COUNT][4] = {
    { 0x14e78ul, V9X_DCN21_DIRECT, 0x6db6d800ul, 0x00000000ul },
    { 0x005acul, V9X_DCN21_DIRECT, 0x00000030ul, 0x00000010ul },
    { 0x005bcul, V9X_DCN21_DIRECT, 0x00000001ul, 0x005b6184ul },
    { 0x005b8ul, V9X_DCN21_DIRECT, 0x00000000ul, 0x0003a980ul },
    { 0x005acul, V9X_DCN21_DIRECT, 0x00000010ul, 0x00100010ul },
    { 0x161b4ul, V9X_DCN21_DIRECT, 0x00000000ul, 0x00000003ul },
    { 0x160f0ul, V9X_DCN21_DIRECT, 0x00000000ul, 0x00000300ul },
    { 0x0e160ul, 0x25ul,           0x00000000ul, 0x00020001ul },
    { 0x163c0ul, V9X_DCN21_DIRECT, 0x20000000ul, 0x20000001ul },
    { 0x0e160ul, 0x54ul,           0x00000000ul, 0x80000011ul },
    { 0x0e160ul, 0x54ul,           0x80000011ul, 0x80000000ul },
    { 0x16298ul, V9X_DCN21_DIRECT, 0x00000100ul, 0x00000101ul },
    { 0x163c4ul, V9X_DCN21_DIRECT, 0x00008000ul, 0x00008000ul },
    { 0x163d4ul, V9X_DCN21_DIRECT, 0x00000000ul, 0x00000001ul },
    { 0x161a8ul, V9X_DCN21_DIRECT, 0x04000800ul, 0x04000800ul },
    { 0x160f0ul, V9X_DCN21_DIRECT, 0x00000300ul, 0x00000300ul },
    { 0x161b0ul, V9X_DCN21_DIRECT, 0x00000000ul, 0x00000000ul },
    { 0x16180ul, V9X_DCN21_DIRECT, 0x00000000ul, 0x00000000ul },
    { 0x163acul, V9X_DCN21_DIRECT, 0x00000000ul, 0x00000010ul },
    { 0x163acul, V9X_DCN21_DIRECT, 0x00000010ul, 0x00001110ul },
    { 0x163acul, V9X_DCN21_DIRECT, 0x00001110ul, 0x00001111ul },
    { 0x161a8ul, V9X_DCN21_DIRECT, 0x04000800ul, 0x04000801ul }
};

/* AFMT_60958_CS_UPDATE and AFMT_AUDIO_INFO_UPDATE read back without the
 * bit just set (2026-12-02 record): the expected write is before | bit. */
#define STROBE_CS_UPDATE   14u
#define STROBE_INFO_UPDATE 16u

/* HOT_PLUG_CONTROL's bit 4 is not written by the list: it read back set
 * after AUDIO_ENABLED went on and clear after the next write (80000011h,
 * then 80000000h), so the hardware owns it. Compared without it. */
#define HOT_PLUG_ENABLE    9u
#define HOT_PLUG_UNGATE    10u
#define HOT_PLUG_HW_BIT    0x00000010ul

static void test_measured_list(void)
{
    struct v9x_dcn21_audio_op ops[V9X_DCN21_AUDIO_OP_MAX];
    v9x_u16 count;
    v9x_u16 index;
    v9x_u32 written;

    count = v9x_dcn21_audio_build(3u, ops);
    DCNCHECK(count == MEASURED_COUNT);
    if (count != MEASURED_COUNT) {
        return;
    }
    for (index = 0u; index < MEASURED_COUNT; ++index) {
        DCNCHECK(ops[index].offset == measured[index][0]);
        DCNCHECK(ops[index].index == measured[index][1]);
        written = (measured[index][2] & ops[index].keep) | ops[index].set;
        if (index == STROBE_CS_UPDATE) {
            DCNCHECK(written == (measured[index][2] | 0x04000000ul));
        } else if (index == STROBE_INFO_UPDATE) {
            DCNCHECK(written == (measured[index][2] | 0x00000080ul));
        } else if (index == HOT_PLUG_ENABLE || index == HOT_PLUG_UNGATE) {
            DCNCHECK((written & ~HOT_PLUG_HW_BIT) ==
                     (measured[index][3] & ~HOT_PLUG_HW_BIT));
        } else {
            DCNCHECK(written == measured[index][3]);
        }
    }
}

static void test_other_encoders(void)
{
    struct v9x_dcn21_audio_op ops[V9X_DCN21_AUDIO_OP_MAX];
    v9x_u16 count;

    /* Encoder 0 pairs with endpoint 0: index register E118h, AFMT source
     * 0, its own blocks at encoder 0's offsets. */
    count = v9x_dcn21_audio_build(0u, ops);
    DCNCHECK(count == MEASURED_COUNT);
    DCNCHECK(ops[5].offset == 0x155b4ul && ops[5].set == 0ul);
    DCNCHECK(ops[7].offset == 0x0e118ul);
    DCNCHECK(ops[20].offset == 0x157acul);

    /* Encoder 4 has no connected endpoint: nothing. */
    DCNCHECK(v9x_dcn21_audio_build(4u, ops) == 0u);
    DCNCHECK(v9x_dcn21_audio_build(9u, ops) == 0u);
}

static void test_pick_encoder(void)
{
    /* M-VEYK4N under ReBIOS (V9XRNAE state): DIG3 enabled, DP SST
     * (BE_CNTL 20000800h), video stream on; the others 00010000h / 100h /
     * 00100200h. */
    v9x_u32 be_cntl[V9X_DCN21_ENCODER_COUNT] = {
        0x00010000ul, 0x00010000ul, 0x00010000ul, 0x20000800ul, 0x00010000ul
    };
    v9x_u32 be_en[V9X_DCN21_ENCODER_COUNT] = {
        0x00000100ul, 0x00000100ul, 0x00000100ul, 0x00000101ul, 0x00000100ul
    };
    v9x_u32 vid[V9X_DCN21_ENCODER_COUNT] = {
        0x00100200ul, 0x00100200ul, 0x00100200ul, 0x00010201ul, 0x00100200ul
    };

    DCNCHECK(v9x_dcn21_audio_pick_encoder(be_cntl, be_en, vid) == 3u);

    /* A second DP stream: refused rather than guessed. */
    be_cntl[1] = 0x20000800ul;
    be_en[1] = 0x00000101ul;
    vid[1] = 0x00010201ul;
    DCNCHECK(v9x_dcn21_audio_pick_encoder(be_cntl, be_en, vid) ==
             V9X_DCN21_NO_ENCODER);

    /* HDMI mode on the only enabled encoder (DIG_MODE 3): not DP. */
    be_en[1] = 0x00000100ul;
    be_cntl[3] = 0x20030800ul;
    DCNCHECK(v9x_dcn21_audio_pick_encoder(be_cntl, be_en, vid) ==
             V9X_DCN21_NO_ENCODER);

    /* Video stream off: no picture, no audio. */
    be_cntl[3] = 0x20000800ul;
    vid[3] = 0x00010200ul;
    DCNCHECK(v9x_dcn21_audio_pick_encoder(be_cntl, be_en, vid) ==
             V9X_DCN21_NO_ENCODER);
}

unsigned int v9x_run_dcn21_audio_tests(void)
{
    test_measured_list();
    test_other_encoders();
    test_pick_encoder();
    if (dcn21_failures == 0u) {
        printf("dcn21_audio: ok\n");
    }
    return dcn21_failures;
}
