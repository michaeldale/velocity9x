/*
 * Display audio: what the sink takes, and the mode-dependent values an
 * HDMI audio stream needs (docs\plans\display-audio-hdmi-dp.md Phase 2).
 *
 * The display driver turns HDMI audio on after each mode set; the audio
 * driver keeps the controller and codec. Which sink gets audio, the audio
 * DTO, the audio clock regeneration (ACR) values and the AVI infoframe are
 * judgement and arithmetic, so they live here, host-tested, and every
 * display-engine backend calls them (src\chipsets\ati\evergreen\eg_audio.c
 * for DCE4). Nothing here does I/O.
 *
 * The 16-bit driver runs this from LEAFCODE (velocity9x\leaf16.h), where a
 * 32-bit multiply or divide cannot be called. The table's ACR values are
 * precomputed and checked by the host tests against Linux's own
 * computation; for a timing outside it, the clock and the ACR values are
 * computed by shift-and-add arithmetic (display_audio.c), tested the same
 * way.
 */
#ifndef VELOCITY9X_DISPLAY_AUDIO_H
#define VELOCITY9X_DISPLAY_AUDIO_H

#include "velocity9x/types.h"
#include "velocity9x/leaf16.h"

/* What a CEA-861 extension block says about the sink. */
struct v9x_display_audio_sink {
    v9x_u16 hdmi;            /* the HDMI vendor-specific data block is there */
    v9x_u16 audio;           /* basic audio, or an LPCM short audio descriptor */
    v9x_u16 lpcm_from_sad;   /* the LPCM fields came from a descriptor */
    v9x_u8 lpcm_channels;    /* channels - 1, CEA SAD byte 1 bits 2:0 */
    v9x_u8 lpcm_rates;       /* CEA SAD byte 2: bit 0 32 kHz, 1 44.1, 2 48 ... */
    v9x_u8 lpcm_sizes;       /* CEA SAD byte 3: bit 0 16-bit, 1 20, 2 24 */
    v9x_u8 speakers;         /* speaker allocation data block byte 1 */
};

/*
 * Parse EDID block 1. V9X_TRUE when it is a CEA-861 extension (tag 02h)
 * with a valid checksum, the sink filled; V9X_FALSE, sink zeroed,
 * otherwise. A sink with basic audio but no LPCM descriptor gets the
 * basic-audio LPCM (2 channels, 32/44.1/48 kHz, 16-bit, CEA-861-D 7.5.2);
 * a sink with no speaker allocation block gets allocation 5, the value
 * Linux radeon uses then (dce4_afmt_hdmi_write_speaker_allocation).
 */
v9x_u16 V9X_LEAF_FAR v9x_display_audio_parse_cea(
    const v9x_u8 *block, struct v9x_display_audio_sink *sink);

/* HDMI audio is turned on only for an HDMI sink that takes audio: a DVI
 * sink is left in DVI signalling, where data islands could break its
 * picture. */
v9x_u16 V9X_LEAF_FAR v9x_display_audio_wanted(
    const struct v9x_display_audio_sink *sink);

/* The ELD-side LPCM short audio descriptor register value in the layout
 * Linux's evergreen_hdmi_write_sad_regs writes (MAX_CHANNELS 2:0,
 * SUPPORTED_FREQUENCIES 15:8, DESCRIPTOR_BYTE_2 23:16,
 * SUPPORTED_FREQUENCIES_STEREO 31:24). */
v9x_u32 V9X_LEAF_FAR v9x_display_audio_lpcm_descriptor(
    const struct v9x_display_audio_sink *sink);

/*
 * A timing the VBIOS drives, known by its totals, with the values an audio
 * stream on it needs. clock_khz is the pixel clock; vic and aspect name
 * the CEA-861 mode for the AVI infoframe (vic 0: a VESA timing, no VIC;
 * aspect 1 = 4:3, 2 = 16:9, 0 none); the ACR N and CTS for 32, 44.1 and
 * 48 kHz are Linux radeon_audio_acr's for the clock.
 */
#define V9X_DISPLAY_AUDIO_ASPECT_NONE  0u
#define V9X_DISPLAY_AUDIO_ASPECT_4_3   1u
#define V9X_DISPLAY_AUDIO_ASPECT_16_9  2u

struct v9x_display_audio_timing {
    v9x_u16 h_total;
    v9x_u16 v_total;
    v9x_u32 clock_khz;
    v9x_u8 vic;
    v9x_u8 aspect;
    v9x_u32 n_32;
    v9x_u32 cts_32;
    v9x_u32 n_44;
    v9x_u32 cts_44;
    v9x_u32 n_48;
    v9x_u32 cts_48;
};

/* The table row for these totals, or 0 if the timing is not one whose
 * clock this driver knows: audio stays off then. */
const struct v9x_display_audio_timing * V9X_LEAF_FAR
v9x_display_audio_timing(v9x_u16 h_total, v9x_u16 v_total);

/*
 * A pixel PLL's output in kHz: reference (10 kHz units, as AtomBIOS
 * FirmwareInfo gives it) x (fb_int + fb_frac / 1,000,000) / ref_div /
 * post_div. 0 when a divider is 0. Exact to under 1 kHz; done in shifts
 * and adds, as LEAFCODE needs.
 */
v9x_u32 V9X_LEAF_FAR v9x_display_audio_pll_khz(v9x_u16 ref_10khz,
                                               v9x_u16 ref_div,
                                               v9x_u16 fb_int,
                                               v9x_u32 fb_frac,
                                               v9x_u16 post_div);

/*
 * A timing the table does not know, from its totals and a pixel clock
 * read from the hardware: no VIC, no aspect, the ACR values by
 * radeon_audio_calc_cts. V9X_FALSE, timing untouched, when the clock
 * gives these totals a refresh outside 23-121 Hz: a clock read from the
 * wrong PLL, which audio must not trust.
 */
v9x_u16 V9X_LEAF_FAR v9x_display_audio_make_timing(
    v9x_u16 h_total, v9x_u16 v_total, v9x_u32 clock_khz,
    struct v9x_display_audio_timing *timing);

/* The table itself, for the host tests. */
const struct v9x_display_audio_timing * V9X_LEAF_FAR
v9x_display_audio_timing_at(v9x_u16 index);
v9x_u16 V9X_LEAF_FAR v9x_display_audio_timing_count(void);

/* The DCE4 HDMI audio DTO for a pixel clock (dce4_hdmi_audio_set_dto):
 * the phase over the clock is 24 MHz times the wall-clock ratio's power
 * of two. */
struct v9x_display_audio_dto {
    v9x_u32 phase;
    v9x_u32 module;
    v9x_u8 wallclock_ratio;
};
void V9X_LEAF_FAR v9x_display_audio_dto(v9x_u32 clock_khz,
                                        struct v9x_display_audio_dto *dto);

/* The AVI infoframe for the timing, packed four dwords as Linux's
 * evergreen_set_avi_packet writes them to AFMT_AVI_INFO0-3: checksum and
 * PB1-PB3, PB4-PB7, PB8-PB11, PB12, PB13 and the version in bits 31:24.
 * RGB, active format present, active aspect same as picture. */
void V9X_LEAF_FAR v9x_display_audio_avi(
    const struct v9x_display_audio_timing *timing, v9x_u32 *words);

#endif
