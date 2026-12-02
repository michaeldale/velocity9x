/*
 * HDMI audio on AMD DCE4: the register operations (eg_audio.h).
 *
 * Every value and the order are the ones V9XEGAE wrote when the 1 kHz
 * tone first reached the HDMI capture from the HD 5450
 * (tools\diag\evergreen_audio_enable_win32.c, `on` then `hdmi`;
 * docs\decisions\2026-12-02-hd5450-wdmhda-26d-silent.md). Register names
 * and fields: Linux radeon evergreend.h and evergreen_reg.h, which this
 * follows step for step (radeon_audio_hdmi_mode_set, dce4_audio_enable,
 * evergreen_hdmi_enable); the encoder-mode registers from running this
 * card's VBIOS DIGxEncoderControl in DVI and HDMI modes
 * (docs\probe\2026-12-02-hd5450-audio-w9qi5a83\sim-dig-mode*.txt), named
 * from amdgpu dce_6_0_d.h. Pure C: no I/O.
 */
#include "velocity9x/eg_audio.h"

/* Global registers. */
#define V9X_EG_DCCG_DTO_SOURCE      0x05acul
#define V9X_EG_DCCG_DTO0_PHASE      0x05b0ul
#define V9X_EG_DCCG_DTO0_MODULE     0x05b4ul
#define V9X_EG_DCCG_DTO0_CNTL       0x05bcul
#define V9X_EG_AZ_HOT_PLUG          0x5e78ul
#define V9X_EG_AZ_CHANNEL_SPEAKER   0x5f78ul
#define V9X_EG_AZ_DESCRIPTOR0       0x5f84ul
#define V9X_EG_AZ_LIPSYNC           0x5fe8ul

/* Per-DIG registers, at DIG0's offsets. */
#define V9X_EG_DIG_CLOCK_PATTERN    0x700cul
#define V9X_EG_HDMI_CONTROL         0x7030ul
#define V9X_EG_HDMI_AUDIO_PACKET    0x7038ul
#define V9X_EG_HDMI_ACR_PACKET      0x703cul
#define V9X_EG_HDMI_VBI_PACKET      0x7040ul
#define V9X_EG_HDMI_INFOFRAME0      0x7044ul
#define V9X_EG_HDMI_INFOFRAME1      0x7048ul
#define V9X_EG_HDMI_GC              0x7058ul
#define V9X_EG_AFMT_PACKET2         0x705cul
#define V9X_EG_AFMT_AVI_INFO0       0x7084ul
#define V9X_EG_HDMI_ACR_32_0        0x70dcul
#define V9X_EG_AFMT_60958_0         0x7104ul
#define V9X_EG_AFMT_60958_1         0x7108ul
#define V9X_EG_AFMT_60958_2         0x7120ul
#define V9X_EG_AFMT_AUDIO_PACKET    0x712cul
#define V9X_EG_AFMT_INFOFRAME0      0x7134ul
#define V9X_EG_TMDS_CTL_BITS        0x720cul

/* Fields. */
#define V9X_EG_GC_AVMUTE            0x00000001ul
#define V9X_EG_HDMI_CONNECTION      0x00010000ul
#define V9X_EG_DP_CONNECTION        0x00020000ul
#define V9X_EG_SPEAKER_MASK         0x0000007ful
#define V9X_EG_DTO_WALLCLOCK_MASK   0x00000007ul
#define V9X_EG_DTO1_USE_512FBR      0x00000008ul
#define V9X_EG_LIPSYNC_UNKNOWN      0x0000fffful  /* video 255, audio 255 */
#define V9X_EG_VBI_NULL_GC_CONT     0x00000031ul  /* NULL_SEND|GC_SEND|GC_CONT */
#define V9X_EG_DEEP_COLOR_MASK      0x31000000ul  /* ENABLE | DEPTH */
#define V9X_EG_ACR_SOURCE_AUTO      0x00001100ul  /* ACR_SOURCE | AUTO_SEND */
#define V9X_EG_ACR_CTS_SHIFT        12u
#define V9X_EG_ACR_FIELD_MASK       0x000ffffful
#define V9X_EG_AFMT_AUDIO_INFO_UPD  0x00000080ul
#define V9X_EG_60958_0_VALUE        0x00100000ul  /* channel number L = 1 */
#define V9X_EG_60958_1_VALUE        0x00200000ul  /* channel number R = 2 */
#define V9X_EG_60958_2_VALUE        0x00876543ul  /* channels 3-8 */
#define V9X_EG_CHANNEL_ENABLE_ALL   0x0000ff00ul
#define V9X_EG_HDMI_AUDIO_PACKET_V  0x00030010ul  /* DELAY_EN(1), 3 per line */
#define V9X_EG_AFMT_RESET_FIFO      0x00000800ul
#define V9X_EG_AFMT_60958_CS_UPDATE 0x04000000ul
#define V9X_EG_AFMT_SAMPLE_SEND     0x00000001ul
#define V9X_EG_AVI_LINE_MASK        0x0000003ful
#define V9X_EG_AVI_LINE             0x00000002ul
#define V9X_EG_AZ_AUDIO_ENABLED     0x8f000000ul  /* AUDIO_ENABLED | PIN0-3 */
#define V9X_EG_INFOFRAMES_AVI_AUDIO 0x00000033ul  /* AVI and audio, send + cont */
#define V9X_EG_TMDS_CTL_DVI         0x00000001ul
#define V9X_EG_CLOCK_PATTERN_MASK   0x000003fful
#define V9X_EG_CLOCK_PATTERN_TMDS   0x0000001ful
#define V9X_EG_DIG_START            0x00000400ul

#define V9X_EG_KEEP_ALL             0xfffffffful

static const v9x_u32 v9x_eg_dig_offsets[V9X_EG_AUDIO_DIG_COUNT] = {
    0x00000ul, 0x00c00ul, 0x09800ul, 0x0a400ul, 0x0b000ul, 0x0bc00ul
};

v9x_u32 V9X_LEAF_FAR v9x_eg_audio_dig_offset(v9x_u16 index)
{
    if (index >= V9X_EG_AUDIO_DIG_COUNT) {
        return 0ul;
    }
    return v9x_eg_dig_offsets[index];
}

v9x_u16 V9X_LEAF_FAR v9x_eg_audio_pick_dig(const v9x_u32 *fe_cntl,
                                           v9x_u32 crtc)
{
    v9x_u16 index;
    v9x_u16 found = V9X_EG_AUDIO_NO_DIG;

    for (index = 0u; index < V9X_EG_AUDIO_DIG_COUNT; ++index) {
        if ((fe_cntl[index] & V9X_EG_DIG_SYMCLK_FE_ON) == 0ul ||
            (fe_cntl[index] & V9X_EG_DIG_SOURCE_MASK) != crtc) {
            continue;
        }
        if (found != V9X_EG_AUDIO_NO_DIG) {
            return V9X_EG_AUDIO_NO_DIG;
        }
        found = index;
    }
    return found;
}

struct v9x_eg_audio_list {
    struct v9x_eg_audio_op *ops;
    v9x_u16 count;
};

/*
 * PPLL1's fields, as read on the HD 5450 at two clocks (V9XEGAE pll,
 * docs\decisions\2026-12-02-hd5450-pixel-pll-audio-clock.md):
 *
 *   74.25 MHz: 400h 2001h, 404h 002C0010h, 408h 10h, 418h 0
 *              = 27 MHz x 44 / 1 / 16;
 *   79.48 MHz (counted over 120 s): 400h 2001h, 404h 002D0018h, 408h 0Fh,
 *              418h 25559h = 27 MHz x 44.152921 / 1 / 15.
 *
 * The reference divider is in the low bits of 400h (2001h, 2007h, 2002h
 * on the three PLLs of the block; bit 13, set in all three, is not
 * decoded). The feedback integer is 404h bits 26:16. When the fraction is
 * on (404h bit 3), 418h holds it in millionths, 20 bits, the unit
 * AtomBIOS's SetPixelClock v5 takes it in (atombios.h ulFbDivDecFrac),
 * and the integer field reads one more than the divider used: 45 for
 * 44.152921. Read as 45 + fraction the clock would be 81.3 MHz, as 44 +
 * 25559h / 2^20 79.46 MHz; the count says 79.48. The post divider is 408h
 * bits 6:0.
 */
#define V9X_EG_PLL_REF_DIV_MASK     0x000003fful
#define V9X_EG_PLL_FB_INT_SHIFT     16u
#define V9X_EG_PLL_FB_INT_MASK      0x000007fful
#define V9X_EG_PLL_FB_FRAC_ON       0x00000008ul
#define V9X_EG_PLL_FB_FRAC_MASK     0x000ffffful
#define V9X_EG_PLL_POST_DIV_MASK    0x0000007ful

v9x_u32 V9X_LEAF_FAR v9x_eg_audio_pll_khz(v9x_u16 ref_10khz, v9x_u32 ref_div,
                                          v9x_u32 fb_div, v9x_u32 post_div,
                                          v9x_u32 fb_frac)
{
    v9x_u16 fb_int;
    v9x_u32 frac = 0ul;

    fb_int = (v9x_u16)((fb_div >> V9X_EG_PLL_FB_INT_SHIFT) &
                       V9X_EG_PLL_FB_INT_MASK);
    if ((fb_div & V9X_EG_PLL_FB_FRAC_ON) != 0ul) {
        if (fb_int == 0u) {
            return 0ul;
        }
        fb_int = (v9x_u16)(fb_int - 1u);
        frac = fb_frac & V9X_EG_PLL_FB_FRAC_MASK;
    }
    return v9x_display_audio_pll_khz(
        ref_10khz, (v9x_u16)(ref_div & V9X_EG_PLL_REF_DIV_MASK), fb_int, frac,
        (v9x_u16)(post_div & V9X_EG_PLL_POST_DIV_MASK));
}

/* AtomBIOS: the ROM header's offset at 48h, the master data table's at
 * header + 20h, FirmwareInfo its fifth entry (index 4) after the 4-byte
 * table header; the reference clock (usReferenceClock in revision 1.x,
 * usCoreReferenceClock in 2.1, the same place) at 52h in that table. */
#define V9X_EG_ATOM_ROM_HEADER_PTR  0x48ul
#define V9X_EG_ATOM_DATA_MASTER_OFF 0x20ul
#define V9X_EG_ATOM_TABLE_HEADER    4ul
#define V9X_EG_ATOM_FIRMWARE_INDEX  4ul
#define V9X_EG_ATOM_REF_CLOCK_AT    0x52ul

static v9x_u16 v9x_eg_rom16(const v9x_u8 *rom, v9x_u32 at)
{
    return (v9x_u16)(rom[at] | ((v9x_u16)rom[at + 1ul] << 8));
}

v9x_u16 V9X_LEAF_FAR v9x_eg_audio_ref_10khz(const v9x_u8 *rom,
                                            v9x_u32 rom_bytes)
{
    v9x_u32 header;
    v9x_u32 master;
    v9x_u32 entry;
    v9x_u32 table;

    if (rom_bytes < V9X_EG_ATOM_ROM_HEADER_PTR + 2ul) {
        return 0u;
    }
    header = v9x_eg_rom16(rom, V9X_EG_ATOM_ROM_HEADER_PTR);
    if (header + V9X_EG_ATOM_DATA_MASTER_OFF + 2ul > rom_bytes) {
        return 0u;
    }
    master = v9x_eg_rom16(rom, header + V9X_EG_ATOM_DATA_MASTER_OFF);
    entry = master + V9X_EG_ATOM_TABLE_HEADER +
            2ul * V9X_EG_ATOM_FIRMWARE_INDEX;
    if (master == 0ul || entry + 2ul > rom_bytes) {
        return 0u;
    }
    table = v9x_eg_rom16(rom, entry);
    if (table == 0ul ||
        table + V9X_EG_ATOM_REF_CLOCK_AT + 2ul > rom_bytes ||
        v9x_eg_rom16(rom, table) < V9X_EG_ATOM_REF_CLOCK_AT + 2ul) {
        return 0u;
    }
    return v9x_eg_rom16(rom, table + V9X_EG_ATOM_REF_CLOCK_AT);
}

static void v9x_eg_rmw(struct v9x_eg_audio_list *list, v9x_u32 offset,
                       v9x_u32 keep, v9x_u32 set)
{
    if (list->count >= V9X_EG_AUDIO_OP_MAX) {
        return;
    }
    list->ops[list->count].offset = offset;
    list->ops[list->count].keep = keep;
    list->ops[list->count].set = set;
    ++list->count;
}

static void v9x_eg_write(struct v9x_eg_audio_list *list, v9x_u32 offset,
                         v9x_u32 value)
{
    v9x_eg_rmw(list, offset, 0ul, value);
}

v9x_u16 V9X_LEAF_FAR v9x_eg_audio_build(
    v9x_u16 dig, v9x_u32 fe_cntl,
    const struct v9x_display_audio_sink *sink,
    const struct v9x_display_audio_timing *timing,
    struct v9x_eg_audio_op *ops)
{
    struct v9x_eg_audio_list list;
    struct v9x_display_audio_dto dto;
    v9x_u32 avi[4];
    v9x_u32 base;

    if (dig >= V9X_EG_AUDIO_DIG_COUNT) {
        return 0u;
    }
    base = v9x_eg_dig_offsets[dig];
    list.ops = ops;
    list.count = 0u;

    /* radeon_audio_hdmi_mode_set: mute first (dce4_set_mute). */
    v9x_eg_rmw(&list, V9X_EG_HDMI_GC + base, V9X_EG_KEEP_ALL,
               V9X_EG_GC_AVMUTE);

    /* dce4_afmt_hdmi_write_speaker_allocation: HDMI connection. */
    v9x_eg_rmw(&list, V9X_EG_AZ_CHANNEL_SPEAKER,
               ~(V9X_EG_DP_CONNECTION | V9X_EG_SPEAKER_MASK),
               V9X_EG_HDMI_CONNECTION |
               ((v9x_u32)sink->speakers & V9X_EG_SPEAKER_MASK));

    /* evergreen_hdmi_write_sad_regs: the LPCM descriptor. */
    v9x_eg_write(&list, V9X_EG_AZ_DESCRIPTOR0,
                 v9x_display_audio_lpcm_descriptor(sink));

    /* dce4_afmt_write_latency_fields, no latency fields known. */
    v9x_eg_write(&list, V9X_EG_AZ_LIPSYNC, V9X_EG_LIPSYNC_UNKNOWN);

    /* dce4_hdmi_audio_set_dto: DTO0 from CRTC0. On DCE4 this is also the
     * HD Audio controller's clock: without it WDMHDA's stream ran at
     * ~80 KB/s and stopped early. */
    v9x_display_audio_dto(timing->clock_khz, &dto);
    v9x_eg_rmw(&list, V9X_EG_DCCG_DTO0_CNTL,
               ~(V9X_EG_DTO_WALLCLOCK_MASK | V9X_EG_DTO1_USE_512FBR),
               (v9x_u32)dto.wallclock_ratio);
    v9x_eg_write(&list, V9X_EG_DCCG_DTO_SOURCE, 0ul);
    v9x_eg_write(&list, V9X_EG_DCCG_DTO0_PHASE, dto.phase);
    v9x_eg_write(&list, V9X_EG_DCCG_DTO0_MODULE, dto.module);

    /* dce4_set_vbi_packet. */
    v9x_eg_write(&list, V9X_EG_HDMI_VBI_PACKET + base,
                 V9X_EG_VBI_NULL_GC_CONT);

    /* dce4_hdmi_set_color_depth: 8 bpc, deep colour off. */
    v9x_eg_rmw(&list, V9X_EG_HDMI_CONTROL + base, ~V9X_EG_DEEP_COLOR_MASK,
               0ul);

    /* evergreen_hdmi_update_acr, 8 bpc: software CTS, sent as needed. */
    v9x_eg_write(&list, V9X_EG_HDMI_ACR_PACKET + base,
                 V9X_EG_ACR_SOURCE_AUTO);
    v9x_eg_write(&list, V9X_EG_HDMI_ACR_32_0 + base,
                 (timing->cts_32 & V9X_EG_ACR_FIELD_MASK) <<
                 V9X_EG_ACR_CTS_SHIFT);
    v9x_eg_write(&list, V9X_EG_HDMI_ACR_32_0 + base + 0x04ul,
                 timing->n_32 & V9X_EG_ACR_FIELD_MASK);
    v9x_eg_write(&list, V9X_EG_HDMI_ACR_32_0 + base + 0x08ul,
                 (timing->cts_44 & V9X_EG_ACR_FIELD_MASK) <<
                 V9X_EG_ACR_CTS_SHIFT);
    v9x_eg_write(&list, V9X_EG_HDMI_ACR_32_0 + base + 0x0cul,
                 timing->n_44 & V9X_EG_ACR_FIELD_MASK);
    v9x_eg_write(&list, V9X_EG_HDMI_ACR_32_0 + base + 0x10ul,
                 (timing->cts_48 & V9X_EG_ACR_FIELD_MASK) <<
                 V9X_EG_ACR_CTS_SHIFT);
    v9x_eg_write(&list, V9X_EG_HDMI_ACR_32_0 + base + 0x14ul,
                 timing->n_48 & V9X_EG_ACR_FIELD_MASK);

    /* dce4_set_audio_packet. */
    v9x_eg_write(&list, V9X_EG_AFMT_INFOFRAME0 + base,
                 V9X_EG_AFMT_AUDIO_INFO_UPD);
    v9x_eg_write(&list, V9X_EG_AFMT_60958_0 + base, V9X_EG_60958_0_VALUE);
    v9x_eg_write(&list, V9X_EG_AFMT_60958_1 + base, V9X_EG_60958_1_VALUE);
    v9x_eg_write(&list, V9X_EG_AFMT_60958_2 + base, V9X_EG_60958_2_VALUE);
    v9x_eg_write(&list, V9X_EG_AFMT_PACKET2 + base,
                 V9X_EG_CHANNEL_ENABLE_ALL);
    v9x_eg_write(&list, V9X_EG_HDMI_AUDIO_PACKET + base,
                 V9X_EG_HDMI_AUDIO_PACKET_V);
    v9x_eg_rmw(&list, V9X_EG_AFMT_AUDIO_PACKET + base, V9X_EG_KEEP_ALL,
               V9X_EG_AFMT_RESET_FIFO | V9X_EG_AFMT_60958_CS_UPDATE);

    /* evergreen_set_avi_packet. */
    v9x_display_audio_avi(timing, avi);
    v9x_eg_write(&list, V9X_EG_AFMT_AVI_INFO0 + base, avi[0]);
    v9x_eg_write(&list, V9X_EG_AFMT_AVI_INFO0 + base + 0x04ul, avi[1]);
    v9x_eg_write(&list, V9X_EG_AFMT_AVI_INFO0 + base + 0x08ul, avi[2]);
    v9x_eg_write(&list, V9X_EG_AFMT_AVI_INFO0 + base + 0x0cul, avi[3]);
    v9x_eg_rmw(&list, V9X_EG_HDMI_INFOFRAME1 + base, ~V9X_EG_AVI_LINE_MASK,
               V9X_EG_AVI_LINE);

    /* dce4_set_mute(false). */
    v9x_eg_rmw(&list, V9X_EG_HDMI_GC + base, ~V9X_EG_GC_AVMUTE, 0ul);

    /* dce4_audio_enable, all four pins (radeon_audio_enable mask 0Fh). */
    v9x_eg_rmw(&list, V9X_EG_AZ_HOT_PLUG, V9X_EG_KEEP_ALL,
               V9X_EG_AZ_AUDIO_ENABLED);

    /* evergreen_hdmi_enable(true), a sink with audio. */
    v9x_eg_write(&list, V9X_EG_HDMI_INFOFRAME0 + base,
                 V9X_EG_INFOFRAMES_AVI_AUDIO);
    v9x_eg_rmw(&list, V9X_EG_AFMT_AUDIO_PACKET + base, V9X_EG_KEEP_ALL,
               V9X_EG_AFMT_SAMPLE_SEND);

    /* The encoder from DVI to HDMI, as the VBIOS's DIGxEncoderControl
     * does it in HDMI mode: the mode field, TMDS_CTL_BITS bit 0 clear, the
     * TMDS clock pattern, and DIG_START (it reads back clear; set then
     * cleared). Skipped when the VBIOS already chose HDMI. */
    if ((fe_cntl & V9X_EG_DIG_MODE_MASK) != V9X_EG_DIG_MODE_HDMI) {
        v9x_eg_rmw(&list, V9X_EG_DIG_FE_CNTL + base, ~V9X_EG_DIG_MODE_MASK,
                   V9X_EG_DIG_MODE_HDMI);
        v9x_eg_rmw(&list, V9X_EG_TMDS_CTL_BITS + base, ~V9X_EG_TMDS_CTL_DVI,
                   0ul);
        v9x_eg_rmw(&list, V9X_EG_DIG_CLOCK_PATTERN + base,
                   ~V9X_EG_CLOCK_PATTERN_MASK, V9X_EG_CLOCK_PATTERN_TMDS);
        v9x_eg_rmw(&list, V9X_EG_DIG_FE_CNTL + base, V9X_EG_KEEP_ALL,
                   V9X_EG_DIG_START);
        v9x_eg_rmw(&list, V9X_EG_DIG_FE_CNTL + base, ~V9X_EG_DIG_START, 0ul);
    }
    return list.count;
}
