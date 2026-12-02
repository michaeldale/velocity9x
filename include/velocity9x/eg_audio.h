/*
 * HDMI audio on AMD DCE4 (Evergreen: HD 5450 Cedar, HD 5570 Redwood,
 * HD 5770 Juniper): the register operations, as data.
 *
 * docs\plans\display-audio-hdmi-dp.md Phase 3. The sequence is the one
 * measured working on the HD 5450 under Windows 98
 * (docs\decisions\2026-12-02-hd5450-wdmhda-26d-silent.md, V9XEGAE `on`
 * then `hdmi`): Linux radeon's radeon_audio_hdmi_mode_set,
 * dce4_audio_enable and evergreen_hdmi_enable, then the encoder switched
 * from the VBIOS's DVI mode to HDMI as the VBIOS's own DIGxEncoderControl
 * does it. Building the list is pure C with host tests; the 16-bit backend
 * (src\chipsets\ati\evergreen\eg_audio16.c) reads the encoder state, asks
 * for the list and applies it, one 32-bit read-modify-write each.
 */
#ifndef VELOCITY9X_EG_AUDIO_H
#define VELOCITY9X_EG_AUDIO_H

#include "velocity9x/types.h"
#include "velocity9x/leaf16.h"
#include "velocity9x/display_audio.h"

/* Six DIG encoders on DCE4 (Linux radeon_afmt_init), each with its HDMI,
 * AFMT and front-end block at these offsets from DIG0's
 * (evergreen_reg.h NI_DIG0-5). */
#define V9X_EG_AUDIO_DIG_COUNT   6u
#define V9X_EG_AUDIO_NO_DIG      V9X_EG_AUDIO_DIG_COUNT

/* Registers read before building (evergreend.h, evergreen_reg.h; the
 * encoder-mode ones named from amdgpu dce_6_0_d.h). */
#define V9X_EG_DIG_FE_CNTL       0x7000ul
#define V9X_EG_CRTC0_H_TOTAL     0x6e00ul
#define V9X_EG_CRTC0_V_TOTAL     0x6e1cul
#define V9X_EG_CRTC0_CONTROL     0x6e70ul
#define V9X_EG_CRTC_ENABLE       0x00000001ul

/* DIG_FE_CNTL fields (DCE4, found by running the VBIOS's DIGxEncoderControl
 * with DVI and HDMI modes): the CRTC it scans, its symbol clock, and the
 * encoder mode. */
#define V9X_EG_DIG_SOURCE_MASK   0x00000007ul
#define V9X_EG_DIG_SYMCLK_FE_ON  0x01000000ul
#define V9X_EG_DIG_MODE_MASK     0x00007000ul
#define V9X_EG_DIG_MODE_HDMI     0x00003000ul

/*
 * PPLL1, the pixel PLL the VBIOS's mode set drives CRTC0 from on the HD
 * 5450 (V9XEGAE pll; evergreen_reg.h names only EVERGREEN_P1PLL_SS_CNTL
 * 414h in this block): reference divider 400h, feedback divider 404h,
 * post divider 408h, the feedback fraction 418h.
 */
#define V9X_EG_PPLL1_REF_DIV     0x0400ul
#define V9X_EG_PPLL1_FB_DIV      0x0404ul
#define V9X_EG_PPLL1_POST_DIV    0x0408ul
#define V9X_EG_PPLL1_FB_FRAC     0x0418ul

/* PPLL1's output in kHz from the four registers as read and the
 * reference clock (v9x_eg_audio_ref_10khz). 0 if a divider reads 0. */
v9x_u32 V9X_LEAF_FAR v9x_eg_audio_pll_khz(v9x_u16 ref_10khz, v9x_u32 ref_div,
                                          v9x_u32 fb_div, v9x_u32 post_div,
                                          v9x_u32 fb_frac);

/* The pixel PLL reference clock in 10 kHz units from the VBIOS image's
 * FirmwareInfo table (Linux radeon_atom_get_clock_info's
 * p1pll->reference_freq), 0 if the image has none. */
v9x_u16 V9X_LEAF_FAR v9x_eg_audio_ref_10khz(const v9x_u8 *rom,
                                            v9x_u32 rom_bytes);

struct v9x_eg_audio_op {
    v9x_u32 offset;
    v9x_u32 keep;
    v9x_u32 set;
};

#define V9X_EG_AUDIO_OP_MAX      48u

/* The register offset of DIG index's block relative to DIG0's (0 for an
 * index past the last). */
v9x_u32 V9X_LEAF_FAR v9x_eg_audio_dig_offset(v9x_u16 index);

/* The DIG driving the screen: the one whose front end has its symbol clock
 * on and scans crtc. V9X_EG_AUDIO_NO_DIG when none or more than one does,
 * so audio is left alone rather than put on a guessed encoder. */
v9x_u16 V9X_LEAF_FAR v9x_eg_audio_pick_dig(const v9x_u32 *fe_cntl,
                                           v9x_u32 crtc);

/*
 * The operations that turn HDMI audio on for the DIG at index, scanning
 * CRTC0 at timing, for sink, given that DIG's DIG_FE_CNTL as read. The
 * encoder-mode switch comes last and only when the mode field is not
 * HDMI already. Returns the number of operations written to ops (at most
 * V9X_EG_AUDIO_OP_MAX), 0 for a bad index.
 */
v9x_u16 V9X_LEAF_FAR v9x_eg_audio_build(
    v9x_u16 dig, v9x_u32 fe_cntl,
    const struct v9x_display_audio_sink *sink,
    const struct v9x_display_audio_timing *timing,
    struct v9x_eg_audio_op *ops);

#endif
