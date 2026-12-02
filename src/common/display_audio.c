/*
 * Display audio: sink, timing, DTO and AVI infoframe (display_audio.h).
 *
 * Sources: CEA-861-D (the extension block, short audio descriptors, the
 * speaker allocation block, the AVI infoframe), HDMI 1.3a section 8.3 (the
 * vendor-specific block's IEEE OUI 000C03h) and Linux radeon's
 * radeon_audio.c (radeon_audio_acr's table and radeon_audio_calc_cts for
 * clocks outside it) and evergreen_hdmi.c (dce4_hdmi_audio_set_dto,
 * evergreen_hdmi_write_sad_regs, evergreen_set_avi_packet). The values for
 * 1280x720p60 were measured working on the HD 5450
 * (docs\decisions\2026-12-02-hd5450-wdmhda-26d-silent.md).
 */
#include "velocity9x/display_audio.h"

#define V9X_CEA_TAG              0x02u
#define V9X_CEA_BASIC_AUDIO      0x40u
#define V9X_CEA_BLOCK_AUDIO      1u
#define V9X_CEA_BLOCK_VENDOR     3u
#define V9X_CEA_BLOCK_SPEAKER    4u
#define V9X_CEA_SAD_BYTES        3u
#define V9X_CEA_FORMAT_LPCM      1u
#define V9X_CEA_BLOCK_BYTES      128u

/* CEA-861-D 7.5.2: basic audio is 2-channel LPCM at 32, 44.1 and 48 kHz,
 * 16-bit. Linux's fallback speaker allocation when the EDID has none. */
#define V9X_BASIC_CHANNELS       1u
#define V9X_BASIC_RATES          0x07u
#define V9X_BASIC_SIZES          0x01u
#define V9X_DEFAULT_SPEAKERS     5u

/* DCE4 audio DTO (dce4_hdmi_audio_set_dto): the reference is 24 MHz. */
#define V9X_DTO_UNIT_KHZ         24000ul

/* AVI infoframe header (CEA-861-D 6.4): type, version, length. */
#define V9X_AVI_TYPE             0x82u
#define V9X_AVI_VERSION          0x02u
#define V9X_AVI_LENGTH           0x0du
#define V9X_AVI_PB1_ACTIVE_INFO  0x10u  /* A0: active format present */
#define V9X_AVI_PB2_SAME_ASPECT  0x08u  /* active aspect = picture */

static const struct v9x_display_audio_timing v9x_timings[] = {
    /* 640x480p60, CEA VIC 1 and the VESA DMT timing alike */
    { 800u, 525u, 25175ul, 1u, V9X_DISPLAY_AUDIO_ASPECT_4_3,
      4096ul, 25175ul, 28224ul, 125875ul, 6144ul, 25175ul },
    /* 720x480p60 */
    { 858u, 525u, 27000ul, 2u, V9X_DISPLAY_AUDIO_ASPECT_4_3,
      4096ul, 27000ul, 6272ul, 30000ul, 6144ul, 27000ul },
    /* 720x576p50 */
    { 864u, 625u, 27000ul, 17u, V9X_DISPLAY_AUDIO_ASPECT_4_3,
      4096ul, 27000ul, 6272ul, 30000ul, 6144ul, 27000ul },
    /* 1280x720p60: the HD 5450 VBIOS's timing under a 640x480 desktop */
    { 1650u, 750u, 74250ul, 4u, V9X_DISPLAY_AUDIO_ASPECT_16_9,
      4096ul, 74250ul, 6272ul, 82500ul, 6144ul, 74250ul },
    /* 1280x720p50 */
    { 1980u, 750u, 74250ul, 19u, V9X_DISPLAY_AUDIO_ASPECT_16_9,
      4096ul, 74250ul, 6272ul, 82500ul, 6144ul, 74250ul },
    /* 1920x1080p60 */
    { 2200u, 1125u, 148500ul, 16u, V9X_DISPLAY_AUDIO_ASPECT_16_9,
      4096ul, 148500ul, 6272ul, 165000ul, 6144ul, 148500ul },
    /* 1920x1080p50 */
    { 2640u, 1125u, 148500ul, 31u, V9X_DISPLAY_AUDIO_ASPECT_16_9,
      4096ul, 148500ul, 6272ul, 165000ul, 6144ul, 148500ul },
    /* VESA DMT timings, no VIC; ACR by radeon_audio_calc_cts. */
    /* 800x600@60 */
    { 1056u, 628u, 40000ul, 0u, V9X_DISPLAY_AUDIO_ASPECT_NONE,
      4096ul, 40000ul, 5733ul, 40625ul, 6144ul, 40000ul },
    /* 1024x768@60 */
    { 1344u, 806u, 65000ul, 0u, V9X_DISPLAY_AUDIO_ASPECT_NONE,
      4096ul, 65000ul, 7056ul, 81250ul, 6144ul, 65000ul },
    /* 1280x1024@60 */
    { 1688u, 1066u, 108000ul, 0u, V9X_DISPLAY_AUDIO_ASPECT_NONE,
      4096ul, 108000ul, 5684ul, 108750ul, 6144ul, 108000ul },
    /* 1280x960@60 */
    { 1800u, 1000u, 108000ul, 0u, V9X_DISPLAY_AUDIO_ASPECT_NONE,
      4096ul, 108000ul, 5684ul, 108750ul, 6144ul, 108000ul },
    /* 1280x800@60 */
    { 1680u, 831u, 83500ul, 0u, V9X_DISPLAY_AUDIO_ASPECT_NONE,
      4096ul, 83500ul, 7056ul, 104375ul, 6144ul, 83500ul },
    /* 1360x768@60 */
    { 1792u, 795u, 85500ul, 0u, V9X_DISPLAY_AUDIO_ASPECT_NONE,
      4096ul, 85500ul, 6272ul, 95000ul, 6144ul, 85500ul },
    /* 1440x900@60 */
    { 1904u, 934u, 106500ul, 0u, V9X_DISPLAY_AUDIO_ASPECT_NONE,
      4096ul, 106500ul, 7056ul, 133125ul, 6144ul, 106500ul },
    /* 1600x1200@60 */
    { 2160u, 1250u, 162000ul, 0u, V9X_DISPLAY_AUDIO_ASPECT_NONE,
      4096ul, 162000ul, 5684ul, 163125ul, 6144ul, 162000ul },
    /* 1680x1050@60 */
    { 2240u, 1089u, 146250ul, 0u, V9X_DISPLAY_AUDIO_ASPECT_NONE,
      4096ul, 146250ul, 6272ul, 162500ul, 6144ul, 146250ul }
};

#define V9X_TIMING_COUNT \
    ((v9x_u16)(sizeof(v9x_timings) / sizeof(v9x_timings[0])))

static void v9x_sink_clear(struct v9x_display_audio_sink *sink)
{
    sink->hdmi = 0u;
    sink->audio = 0u;
    sink->lpcm_from_sad = 0u;
    sink->lpcm_channels = 0u;
    sink->lpcm_rates = 0u;
    sink->lpcm_sizes = 0u;
    sink->speakers = 0u;
}

/* One audio data block's short audio descriptors: the LPCM one with the
 * most channels, as evergreen_hdmi_write_sad_regs picks it. */
static void v9x_parse_audio_block(const v9x_u8 *payload, v9x_u16 length,
                                  struct v9x_display_audio_sink *sink)
{
    v9x_u16 at;
    v9x_u8 channels;

    for (at = 0u; at + V9X_CEA_SAD_BYTES <= length;
         at = (v9x_u16)(at + V9X_CEA_SAD_BYTES)) {
        if (((payload[at] >> 3) & 0x0fu) != V9X_CEA_FORMAT_LPCM) {
            continue;
        }
        channels = (v9x_u8)(payload[at] & 0x07u);
        if (sink->lpcm_from_sad != 0u && channels <= sink->lpcm_channels) {
            continue;
        }
        sink->lpcm_from_sad = 1u;
        sink->audio = 1u;
        sink->lpcm_channels = channels;
        sink->lpcm_rates = (v9x_u8)(payload[at + 1u] & 0x7fu);
        sink->lpcm_sizes = (v9x_u8)(payload[at + 2u] & 0x07u);
    }
}

v9x_u16 V9X_LEAF_FAR v9x_display_audio_parse_cea(
    const v9x_u8 *block, struct v9x_display_audio_sink *sink)
{
    v9x_u16 index;
    v9x_u8 sum;
    v9x_u16 end;
    v9x_u16 at;
    v9x_u16 tag;
    v9x_u16 length;
    const v9x_u8 *payload;

    v9x_sink_clear(sink);
    if (block[0] != V9X_CEA_TAG) {
        return V9X_FALSE;
    }
    sum = 0u;
    for (index = 0u; index < V9X_CEA_BLOCK_BYTES; ++index) {
        sum = (v9x_u8)(sum + block[index]);
    }
    if (sum != 0u) {
        return V9X_FALSE;
    }

    /* Revision 2 and later carry the basic-audio flag in byte 3;
     * revision 3 and later the data block collection from byte 4 up to
     * the detailed timings at byte 2's offset. */
    if (block[1] >= 2u && (block[3] & V9X_CEA_BASIC_AUDIO) != 0u) {
        sink->audio = 1u;
    }
    end = block[2];
    length = 0u;
    if (block[1] >= 3u && end >= 4u && end <= V9X_CEA_BLOCK_BYTES - 1u) {
        for (at = 4u; at < end; at = (v9x_u16)(at + 1u + length)) {
            tag = (v9x_u16)(block[at] >> 5);
            length = (v9x_u16)(block[at] & 0x1fu);
            if (at + 1u + length > end) {
                break;
            }
            payload = block + at + 1u;
            if (tag == V9X_CEA_BLOCK_AUDIO) {
                v9x_parse_audio_block(payload, length, sink);
            } else if (tag == V9X_CEA_BLOCK_VENDOR && length >= 3u &&
                       payload[0] == 0x03u && payload[1] == 0x0cu &&
                       payload[2] == 0x00u) {
                sink->hdmi = 1u;
            } else if (tag == V9X_CEA_BLOCK_SPEAKER && length >= 1u) {
                sink->speakers = (v9x_u8)(payload[0] & 0x7fu);
            }
        }
    }

    if (sink->audio != 0u && sink->lpcm_from_sad == 0u) {
        sink->lpcm_channels = V9X_BASIC_CHANNELS;
        sink->lpcm_rates = V9X_BASIC_RATES;
        sink->lpcm_sizes = V9X_BASIC_SIZES;
    }
    if (sink->speakers == 0u) {
        sink->speakers = V9X_DEFAULT_SPEAKERS;
    }
    return V9X_TRUE;
}

v9x_u16 V9X_LEAF_FAR v9x_display_audio_wanted(
    const struct v9x_display_audio_sink *sink)
{
    return (sink->hdmi != 0u && sink->audio != 0u) ? V9X_TRUE : V9X_FALSE;
}

v9x_u32 V9X_LEAF_FAR v9x_display_audio_lpcm_descriptor(
    const struct v9x_display_audio_sink *sink)
{
    return (v9x_u32)(sink->lpcm_channels & 0x07u) |
           ((v9x_u32)sink->lpcm_rates << 8) |
           ((v9x_u32)sink->lpcm_sizes << 16) |
           ((v9x_u32)sink->lpcm_rates << 24);
}

const struct v9x_display_audio_timing * V9X_LEAF_FAR
v9x_display_audio_timing(v9x_u16 h_total, v9x_u16 v_total)
{
    v9x_u16 index;

    for (index = 0u; index < V9X_TIMING_COUNT; ++index) {
        if (v9x_timings[index].h_total == h_total &&
            v9x_timings[index].v_total == v_total) {
            return &v9x_timings[index];
        }
    }
    return 0;
}

const struct v9x_display_audio_timing * V9X_LEAF_FAR
v9x_display_audio_timing_at(v9x_u16 index)
{
    if (index >= V9X_TIMING_COUNT) {
        return 0;
    }
    return &v9x_timings[index];
}

v9x_u16 V9X_LEAF_FAR v9x_display_audio_timing_count(void)
{
    return V9X_TIMING_COUNT;
}

/*
 * 32-bit multiply and divide by shifts and adds. LEAFCODE cannot call
 * __U4M or __U4D (leaf16.h), and a timing outside the table needs both:
 * the PLL's output and radeon_audio_calc_cts. Both run once per mode set.
 */
static v9x_u32 v9x_da_mul(v9x_u32 a, v9x_u32 b)
{
    v9x_u32 product = 0ul;

    while (b != 0ul) {
        if ((b & 1ul) != 0ul) {
            product += a;
        }
        a <<= 1;
        b >>= 1;
    }
    return product;
}

/* n / d, restoring division; the remainder to *rem. d must be nonzero
 * and below 2^31. */
static v9x_u32 v9x_da_div(v9x_u32 n, v9x_u32 d, v9x_u32 *rem)
{
    v9x_u32 quotient = 0ul;
    v9x_u32 r = 0ul;
    v9x_u16 bit;

    for (bit = 0u; bit < 32u; ++bit) {
        r <<= 1;
        if ((n & 0x80000000ul) != 0ul) {
            r |= 1ul;
        }
        n <<= 1;
        quotient <<= 1;
        if (r >= d) {
            r -= d;
            quotient |= 1ul;
        }
    }
    *rem = r;
    return quotient;
}

static v9x_u32 v9x_da_quot(v9x_u32 n, v9x_u32 d)
{
    v9x_u32 rem;

    return v9x_da_div(n, d, &rem);
}

/* The PLL output is worked in 100 Hz units: the integer feedback term
 * (reference x 100 x fb, below 2^31 for any reference to 100 MHz) and the
 * fraction to 1/10,000 (reference x frac / 100 / 100), which is under
 * 3 kHz of VCO at 27 MHz: below 1 kHz of pixel clock after the post
 * divider, the rounding unit. */
#define V9X_PLL_UNITS_PER_10KHZ  100u
#define V9X_PLL_FRAC_STEP        100ul
#define V9X_PLL_FRAC_LIMIT       1000000ul

v9x_u32 V9X_LEAF_FAR v9x_display_audio_pll_khz(v9x_u16 ref_10khz,
                                               v9x_u16 ref_div,
                                               v9x_u16 fb_int,
                                               v9x_u32 fb_frac,
                                               v9x_u16 post_div)
{
    v9x_u32 vco;
    v9x_u32 divider;

    if (ref_div == 0u || post_div == 0u || fb_frac >= V9X_PLL_FRAC_LIMIT) {
        return 0ul;
    }
    vco = v9x_da_mul(V9X_LEAF_MUL16(ref_10khz, V9X_PLL_UNITS_PER_10KHZ),
                     (v9x_u32)fb_int);
    vco += v9x_da_quot(V9X_LEAF_MUL16(ref_10khz,
                                      v9x_da_quot(fb_frac,
                                                  V9X_PLL_FRAC_STEP)),
                       V9X_PLL_FRAC_STEP);

    /* 100 Hz units over the dividers, to the nearest kHz. */
    divider = V9X_LEAF_MUL16(ref_div, post_div);
    divider = v9x_da_mul(divider, 10ul);
    return v9x_da_quot(vco + v9x_da_quot(divider, 2ul), divider);
}

static v9x_u32 v9x_da_gcd(v9x_u32 a, v9x_u32 b)
{
    v9x_u32 rem;

    while (b != 0ul) {
        (void)v9x_da_div(a, b, &rem);
        a = b;
        b = rem;
    }
    return a;
}

/* radeon_audio_calc_cts: N and CTS for an audio rate on a pixel clock,
 * the smallest fraction scaled up to N of at least 128 x rate / 1000. */
static void v9x_da_acr(v9x_u32 clock_khz, v9x_u32 rate, v9x_u32 *n_out,
                       v9x_u32 *cts_out)
{
    v9x_u32 n = rate << 7;
    v9x_u32 cts = v9x_da_mul(clock_khz, 1000ul);
    v9x_u32 common = v9x_da_gcd(n, cts);
    v9x_u32 scale;

    n = v9x_da_quot(n, common);
    cts = v9x_da_quot(cts, common);
    scale = v9x_da_quot(v9x_da_quot(rate << 7, 1000ul) + (n - 1ul), n);
    *n_out = v9x_da_mul(n, scale);
    *cts_out = v9x_da_mul(cts, scale);
}

/* Refresh bounds for trusting a clock against the totals, and a ceiling
 * above any pixel clock a single-link encoder drives: a larger value is a
 * misread register, and keeps clock x 1000 inside 32 bits. */
#define V9X_REFRESH_MIN_HZ       23ul
#define V9X_REFRESH_MAX_HZ       121ul
#define V9X_CLOCK_MAX_KHZ        600000ul

v9x_u16 V9X_LEAF_FAR v9x_display_audio_make_timing(
    v9x_u16 h_total, v9x_u16 v_total, v9x_u32 clock_khz,
    struct v9x_display_audio_timing *timing)
{
    v9x_u32 pixels;
    v9x_u32 refresh;

    if (h_total == 0u || v_total == 0u || clock_khz == 0ul ||
        clock_khz > V9X_CLOCK_MAX_KHZ) {
        return V9X_FALSE;
    }
    pixels = V9X_LEAF_MUL16(h_total, v_total);
    refresh = v9x_da_quot(v9x_da_mul(clock_khz, 1000ul), pixels);
    if (refresh < V9X_REFRESH_MIN_HZ || refresh >= V9X_REFRESH_MAX_HZ) {
        return V9X_FALSE;
    }

    timing->h_total = h_total;
    timing->v_total = v_total;
    timing->clock_khz = clock_khz;
    timing->vic = 0u;
    timing->aspect = V9X_DISPLAY_AUDIO_ASPECT_NONE;
    v9x_da_acr(clock_khz, 32000ul, &timing->n_32, &timing->cts_32);
    v9x_da_acr(clock_khz, 44100ul, &timing->n_44, &timing->cts_44);
    v9x_da_acr(clock_khz, 48000ul, &timing->n_48, &timing->cts_48);
    return V9X_TRUE;
}

void V9X_LEAF_FAR v9x_display_audio_dto(v9x_u32 clock_khz,
                                        struct v9x_display_audio_dto *dto)
{
    /* dce4_hdmi_audio_set_dto picks by clock / 24000 >= 8, 4, 2; the same
     * thresholds as comparisons, which LEAFCODE can make. */
    dto->module = clock_khz;
    if (clock_khz >= 8ul * V9X_DTO_UNIT_KHZ) {
        dto->phase = 8ul * V9X_DTO_UNIT_KHZ;
        dto->wallclock_ratio = 3u;
    } else if (clock_khz >= 4ul * V9X_DTO_UNIT_KHZ) {
        dto->phase = 4ul * V9X_DTO_UNIT_KHZ;
        dto->wallclock_ratio = 2u;
    } else if (clock_khz >= 2ul * V9X_DTO_UNIT_KHZ) {
        dto->phase = 2ul * V9X_DTO_UNIT_KHZ;
        dto->wallclock_ratio = 1u;
    } else {
        dto->phase = V9X_DTO_UNIT_KHZ;
        dto->wallclock_ratio = 0u;
    }
}

void V9X_LEAF_FAR v9x_display_audio_avi(
    const struct v9x_display_audio_timing *timing, v9x_u32 *words)
{
    v9x_u8 pb1 = V9X_AVI_PB1_ACTIVE_INFO;
    v9x_u8 pb2 = (v9x_u8)((timing->aspect << 4) | V9X_AVI_PB2_SAME_ASPECT);
    v9x_u8 pb4 = timing->vic;
    v9x_u8 sum;

    sum = (v9x_u8)(V9X_AVI_TYPE + V9X_AVI_VERSION + V9X_AVI_LENGTH +
                   pb1 + pb2 + pb4);
    words[0] = (v9x_u32)(v9x_u8)(0u - sum) | ((v9x_u32)pb1 << 8) |
               ((v9x_u32)pb2 << 16);
    words[1] = (v9x_u32)pb4;
    words[2] = 0ul;
    words[3] = (v9x_u32)V9X_AVI_VERSION << 24;
}
