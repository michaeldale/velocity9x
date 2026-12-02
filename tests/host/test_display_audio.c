/*
 * Display audio (display_audio.c) and the DCE4 register list (eg_audio.c).
 *
 * Expected values are the ones measured working on the HD 5450 in the
 * i5-4570 (docs\decisions\2026-12-02-hd5450-wdmhda-26d-silent.md,
 * V9XEGAE-on1.INI and V9XEGAE-hdmi1.INI): 1280x720p60, DIG3 on CRTC0,
 * DTO 48000/74250, the AVI words 00281033h/4/0/02000000h. The ACR rows
 * outside Linux's predefined table are checked against
 * radeon_audio_calc_cts, re-implemented here with 32-bit host arithmetic
 * the 16-bit driver cannot use.
 */
#include <stdio.h>
#include <string.h>

#include "velocity9x/display_audio.h"
#include "velocity9x/eg_audio.h"

static unsigned int audio_failures = 0u;

#define AUDIOCHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #expression); \
        ++audio_failures; \
    } \
} while (0)

/* A CEA-861 revision-3 block: optional HDMI VSDB, one SAD, optional
 * speaker allocation, then a valid checksum. */
static void make_cea(v9x_u8 *block, int hdmi, int sad, int speaker,
                     int basic_audio)
{
    unsigned int at = 4u;
    unsigned int index;
    unsigned int sum;

    memset(block, 0, 128);
    block[0] = 0x02u;
    block[1] = 0x03u;
    block[3] = (v9x_u8)(basic_audio ? 0x40u : 0x00u);
    if (sad) {
        block[at++] = (v9x_u8)((1u << 5) | 3u);
        block[at++] = (v9x_u8)((1u << 3) | 1u);  /* LPCM, 2 channels */
        block[at++] = 0x07u;                     /* 32/44.1/48 kHz */
        block[at++] = 0x07u;                     /* 16/20/24-bit */
    }
    if (hdmi) {
        block[at++] = (v9x_u8)((3u << 5) | 5u);
        block[at++] = 0x03u;
        block[at++] = 0x0cu;
        block[at++] = 0x00u;
        block[at++] = 0x10u;                     /* physical address 1.0.0.0 */
        block[at++] = 0x00u;
    }
    if (speaker) {
        block[at++] = (v9x_u8)((4u << 5) | 3u);
        block[at++] = 0x01u;                     /* FL/FR */
        block[at++] = 0x00u;
        block[at++] = 0x00u;
    }
    block[2] = (v9x_u8)at;
    sum = 0u;
    for (index = 0u; index < 127u; ++index) {
        sum += block[index];
    }
    block[127] = (v9x_u8)(0x100u - (sum & 0xffu));
}

static void test_cea_parse(void)
{
    v9x_u8 block[128];
    struct v9x_display_audio_sink sink;

    make_cea(block, 1, 1, 1, 1);
    AUDIOCHECK(v9x_display_audio_parse_cea(block, &sink) == V9X_TRUE);
    AUDIOCHECK(sink.hdmi == 1u && sink.audio == 1u);
    AUDIOCHECK(sink.lpcm_from_sad == 1u && sink.lpcm_channels == 1u);
    AUDIOCHECK(sink.speakers == 1u);
    AUDIOCHECK(v9x_display_audio_wanted(&sink) == V9X_TRUE);
    /* The value V9XEGAE wrote and the HD 5450 played through. */
    AUDIOCHECK(v9x_display_audio_lpcm_descriptor(&sink) == 0x07070701ul);

    /* A DVI-style sink: CEA block, audio, no HDMI VSDB. No audio then. */
    make_cea(block, 0, 1, 1, 1);
    AUDIOCHECK(v9x_display_audio_parse_cea(block, &sink) == V9X_TRUE);
    AUDIOCHECK(sink.hdmi == 0u);
    AUDIOCHECK(v9x_display_audio_wanted(&sink) == V9X_FALSE);

    /* HDMI with basic audio and no SAD: CEA's basic LPCM; no speaker
     * block: Linux's allocation 5. */
    make_cea(block, 1, 0, 0, 1);
    AUDIOCHECK(v9x_display_audio_parse_cea(block, &sink) == V9X_TRUE);
    AUDIOCHECK(sink.audio == 1u && sink.lpcm_from_sad == 0u);
    AUDIOCHECK(v9x_display_audio_lpcm_descriptor(&sink) == 0x07010701ul);
    AUDIOCHECK(sink.speakers == 5u);

    /* HDMI, no audio at all. */
    make_cea(block, 1, 0, 0, 0);
    AUDIOCHECK(v9x_display_audio_parse_cea(block, &sink) == V9X_TRUE);
    AUDIOCHECK(v9x_display_audio_wanted(&sink) == V9X_FALSE);

    /* Bad checksum, wrong tag: refused, sink zeroed. */
    make_cea(block, 1, 1, 1, 1);
    block[127] = (v9x_u8)(block[127] + 1u);
    AUDIOCHECK(v9x_display_audio_parse_cea(block, &sink) == V9X_FALSE);
    AUDIOCHECK(sink.hdmi == 0u && sink.audio == 0u);
    make_cea(block, 1, 1, 1, 1);
    block[0] = 0x10u;
    AUDIOCHECK(v9x_display_audio_parse_cea(block, &sink) == V9X_FALSE);

    /* A data block running past the timings offset stops the walk
     * without reading beyond it. */
    make_cea(block, 1, 1, 1, 1);
    block[2] = 6u;
    {
        unsigned int index;
        unsigned int sum = 0u;
        for (index = 0u; index < 127u; ++index) {
            sum += block[index];
        }
        block[127] = (v9x_u8)(0x100u - (sum & 0xffu));
    }
    AUDIOCHECK(v9x_display_audio_parse_cea(block, &sink) == V9X_TRUE);
    AUDIOCHECK(sink.hdmi == 0u);
}

/* radeon_audio_calc_cts (Linux v6.12 radeon_audio.c). */
static unsigned long gcd_ul(unsigned long a, unsigned long b)
{
    while (b != 0ul) {
        unsigned long t = a % b;
        a = b;
        b = t;
    }
    return a;
}

static void calc_cts(unsigned long clock, unsigned long freq,
                     unsigned long *n_out, unsigned long *cts_out)
{
    unsigned long n = 128ul * freq;
    unsigned long cts = clock * 1000ul;
    unsigned long div = gcd_ul(n, cts);
    unsigned long mul;

    n /= div;
    cts /= div;
    mul = ((128ul * freq / 1000ul) + (n - 1ul)) / n;
    *n_out = n * mul;
    *cts_out = cts * mul;
}

/* radeon_audio_acr's predefined clocks: those rows come from its table,
 * which for 25175 at 44.1 kHz differs from the computation. */
static int predefined(unsigned long clock)
{
    static const unsigned long clocks[] = {
        25175ul, 25200ul, 27000ul, 27027ul, 54000ul, 54054ul, 74176ul,
        74250ul, 148352ul, 148500ul
    };
    unsigned int index;

    for (index = 0u; index < sizeof(clocks) / sizeof(clocks[0]); ++index) {
        if (clocks[index] == clock) {
            return 1;
        }
    }
    return 0;
}

static void test_timings(void)
{
    const struct v9x_display_audio_timing *timing;
    unsigned long n;
    unsigned long cts;
    v9x_u16 index;

    timing = v9x_display_audio_timing(1650u, 750u);
    AUDIOCHECK(timing != 0);
    if (timing != 0) {
        AUDIOCHECK(timing->clock_khz == 74250ul && timing->vic == 4u);
        AUDIOCHECK(timing->n_48 == 6144ul && timing->cts_48 == 74250ul);
    }
    AUDIOCHECK(v9x_display_audio_timing(1651u, 750u) == 0);

    /* The HD 5450 VBIOS under Quake 3's 1024x768 drives 1664x798; it is
     * not in the table, its clock comes from PPLL1 (test_pll_timing). */
    AUDIOCHECK(v9x_display_audio_timing(1664u, 798u) == 0);

    for (index = 0u; index < v9x_display_audio_timing_count(); ++index) {
        timing = v9x_display_audio_timing_at(index);
        AUDIOCHECK(timing != 0);
        if (timing == 0) {
            continue;
        }
        /* The ACR fields are 20 bits. */
        AUDIOCHECK(timing->n_32 < 0x100000ul && timing->cts_44 < 0x100000ul);
        if (predefined(timing->clock_khz)) {
            continue;
        }
        calc_cts(timing->clock_khz, 32000ul, &n, &cts);
        AUDIOCHECK(timing->n_32 == n && timing->cts_32 == cts);
        calc_cts(timing->clock_khz, 44100ul, &n, &cts);
        AUDIOCHECK(timing->n_44 == n && timing->cts_44 == cts);
        calc_cts(timing->clock_khz, 48000ul, &n, &cts);
        AUDIOCHECK(timing->n_48 == n && timing->cts_48 == cts);
    }
    AUDIOCHECK(v9x_display_audio_timing_at(
        v9x_display_audio_timing_count()) == 0);
}

/* A timing outside the table, from the clock the pixel PLL gives: the
 * HD 5450's PPLL1 under Quake 3 (27 MHz x 44.152921 / 1 / 15), counted at
 * 79,480 kHz over 120 s with V9XEGAE rate. */
static void test_pll_timing(void)
{
    struct v9x_display_audio_timing timing;
    const struct v9x_display_audio_timing *row;
    unsigned long n;
    unsigned long cts;
    v9x_u16 index;

    AUDIOCHECK(v9x_display_audio_pll_khz(2700u, 1u, 44u, 0ul, 16u) ==
               74250ul);
    AUDIOCHECK(v9x_display_audio_pll_khz(2700u, 1u, 44u, 152921ul, 15u) ==
               79475ul);
    AUDIOCHECK(v9x_display_audio_pll_khz(2700u, 0u, 44u, 0ul, 16u) == 0ul);
    AUDIOCHECK(v9x_display_audio_pll_khz(2700u, 1u, 44u, 0ul, 0u) == 0ul);

    AUDIOCHECK(v9x_display_audio_make_timing(1664u, 798u, 79475ul,
                                             &timing) == V9X_TRUE);
    AUDIOCHECK(timing.h_total == 1664u && timing.v_total == 798u);
    AUDIOCHECK(timing.clock_khz == 79475ul && timing.vic == 0u &&
               timing.aspect == V9X_DISPLAY_AUDIO_ASPECT_NONE);
    calc_cts(79475ul, 32000ul, &n, &cts);
    AUDIOCHECK(timing.n_32 == n && timing.cts_32 == cts);
    calc_cts(79475ul, 44100ul, &n, &cts);
    AUDIOCHECK(timing.n_44 == n && timing.cts_44 == cts);
    calc_cts(79475ul, 48000ul, &n, &cts);
    AUDIOCHECK(timing.n_48 == n && timing.cts_48 == cts);

    /* The shift-and-add computation gives every computed table row's
     * values, and accepts every row's clock against its totals. */
    for (index = 0u; index < v9x_display_audio_timing_count(); ++index) {
        row = v9x_display_audio_timing_at(index);
        AUDIOCHECK(row != 0 &&
                   v9x_display_audio_make_timing(row->h_total, row->v_total,
                                                 row->clock_khz,
                                                 &timing) == V9X_TRUE);
        if (row == 0 || predefined(row->clock_khz)) {
            continue;
        }
        AUDIOCHECK(timing.n_32 == row->n_32 && timing.cts_32 == row->cts_32);
        AUDIOCHECK(timing.n_44 == row->n_44 && timing.cts_44 == row->cts_44);
        AUDIOCHECK(timing.n_48 == row->n_48 && timing.cts_48 == row->cts_48);
    }

    /* A clock that makes no sane refresh on these totals (PPLL2's stale
     * 190 MHz on the Quake 3 timing: 143 Hz) is refused, as is zero. */
    AUDIOCHECK(v9x_display_audio_make_timing(1664u, 798u, 190286ul,
                                             &timing) == V9X_FALSE);
    AUDIOCHECK(v9x_display_audio_make_timing(1664u, 798u, 0ul,
                                             &timing) == V9X_FALSE);
    AUDIOCHECK(v9x_display_audio_make_timing(0u, 798u, 79475ul,
                                             &timing) == V9X_FALSE);
}

/* DCE4 PPLL1 as read on the HD 5450 (V9XEGAE pll): 400h ref divider,
 * 404h feedback divider, 408h post divider, 418h the fraction. */
static void test_eg_pll(void)
{
    static v9x_u8 rom[0x200];

    AUDIOCHECK(v9x_eg_audio_pll_khz(2700u, 0x00002001ul, 0x002c0010ul,
                                    0x00000010ul, 0ul) == 74250ul);
    AUDIOCHECK(v9x_eg_audio_pll_khz(2700u, 0x00002001ul, 0x002d0018ul,
                                    0x0000000ful, 0x00025559ul) == 79475ul);

    /* The reference clock from FirmwareInfo (master data table entry 4),
     * offset 52h, 10 kHz units: 2700 on the HD 5450. */
    memset(rom, 0, sizeof(rom));
    rom[0x48] = 0x00u; rom[0x49] = 0x01u;          /* ROM header at 100h */
    rom[0x120] = 0x40u; rom[0x121] = 0x01u;        /* master data at 140h */
    rom[0x14c] = 0x80u; rom[0x14d] = 0x01u;        /* entry 4 at 180h */
    rom[0x180] = 0x5cu;                            /* table size 92 */
    rom[0x182] = 0x02u; rom[0x183] = 0x01u;        /* revision 2.1 */
    rom[0x1d2] = 0x8cu; rom[0x1d3] = 0x0au;        /* 2700 */
    AUDIOCHECK(v9x_eg_audio_ref_10khz(rom, sizeof(rom)) == 2700u);
    AUDIOCHECK(v9x_eg_audio_ref_10khz(rom, 0x1d0ul) == 0u);
    rom[0x14c] = 0u; rom[0x14d] = 0u;
    AUDIOCHECK(v9x_eg_audio_ref_10khz(rom, sizeof(rom)) == 0u);
}

static void test_dto_and_avi(void)
{
    struct v9x_display_audio_dto dto;
    const struct v9x_display_audio_timing *timing;
    v9x_u32 words[4];

    v9x_display_audio_dto(74250ul, &dto);
    AUDIOCHECK(dto.phase == 48000ul && dto.module == 74250ul &&
               dto.wallclock_ratio == 1u);
    v9x_display_audio_dto(25175ul, &dto);
    AUDIOCHECK(dto.phase == 24000ul && dto.wallclock_ratio == 0u);
    v9x_display_audio_dto(148500ul, &dto);
    AUDIOCHECK(dto.phase == 96000ul && dto.wallclock_ratio == 2u);
    v9x_display_audio_dto(192000ul, &dto);
    AUDIOCHECK(dto.phase == 192000ul && dto.wallclock_ratio == 3u);

    timing = v9x_display_audio_timing(1650u, 750u);
    if (timing != 0) {
        v9x_display_audio_avi(timing, words);
        AUDIOCHECK(words[0] == 0x00281033ul);
        AUDIOCHECK(words[1] == 0x00000004ul);
        AUDIOCHECK(words[2] == 0ul);
        AUDIOCHECK(words[3] == 0x02000000ul);
    }
}

/* Applies a list to a register file, as eg_audio16.c does on the chip. */
static unsigned long regs[0x13000u / 4u];

static void apply(const struct v9x_eg_audio_op *ops, v9x_u16 count)
{
    v9x_u16 index;

    for (index = 0u; index < count; ++index) {
        unsigned long *reg = &regs[ops[index].offset >> 2];
        *reg = (*reg & ops[index].keep) | ops[index].set;
    }
}

static void test_eg_list(void)
{
    static const v9x_u32 fe_cntl[V9X_EG_AUDIO_DIG_COUNT] = {
        0x00001000ul, 0x00001000ul, 0x00001000ul,
        0x01002100ul, 0x00001000ul, 0x00000000ul
    };
    struct v9x_eg_audio_op ops[V9X_EG_AUDIO_OP_MAX];
    struct v9x_display_audio_sink sink;
    const struct v9x_display_audio_timing *timing;
    v9x_u8 block[128];
    v9x_u16 count;
    v9x_u16 index;

    /* DIG3 is the one on CRTC0 with its symbol clock on, as measured. */
    AUDIOCHECK(v9x_eg_audio_pick_dig(fe_cntl, 0ul) == 3u);
    AUDIOCHECK(v9x_eg_audio_pick_dig(fe_cntl, 1ul) == V9X_EG_AUDIO_NO_DIG);
    AUDIOCHECK(v9x_eg_audio_dig_offset(3u) == 0x0a400ul);

    make_cea(block, 1, 1, 1, 1);
    AUDIOCHECK(v9x_display_audio_parse_cea(block, &sink) == V9X_TRUE);
    timing = v9x_display_audio_timing(1650u, 750u);
    AUDIOCHECK(timing != 0);
    if (timing == 0) {
        return;
    }

    /* The registers as the VBIOS left them (V9XEGAE-state.INI). */
    memset(regs, 0, sizeof(regs));
    regs[0x005ac >> 2] = 0x00000010ul;
    regs[0x005b4 >> 2] = 0x00000001ul;
    regs[0x005bc >> 2] = 0x00000070ul;
    regs[0x05e78 >> 2] = 0x000000f0ul;
    regs[0x05f84 >> 2] = 0x07010701ul;
    regs[0x11400 >> 2] = 0x01002100ul;
    regs[0x1140c >> 2] = 0x0000001ful;
    regs[0x11430 >> 2] = 0x00000001ul;
    regs[0x11438 >> 2] = 0x00000010ul;
    regs[0x1143c >> 2] = 0x00010000ul;
    regs[0x11458 >> 2] = 0x00000004ul;
    regs[0x1152c >> 2] = 0x04000800ul;
    regs[0x1160c >> 2] = 0x00000001ul;

    count = v9x_eg_audio_build(3u, regs[0x11400 >> 2], &sink, timing, ops);
    AUDIOCHECK(count > 0u && count <= V9X_EG_AUDIO_OP_MAX);
    for (index = 0u; index < count; ++index) {
        AUDIOCHECK((ops[index].offset & 3ul) == 0ul);
        AUDIOCHECK(ops[index].offset < 0x13000ul);
    }
    apply(ops, count);

    /* What the HD 5450 read back after `on` then `hdmi`. */
    AUDIOCHECK(regs[0x005ac >> 2] == 0x00000000ul);
    AUDIOCHECK(regs[0x005b0 >> 2] == 0x0000bb80ul);
    AUDIOCHECK(regs[0x005b4 >> 2] == 0x0001220aul);
    AUDIOCHECK(regs[0x005bc >> 2] == 0x00000071ul);
    AUDIOCHECK(regs[0x05e78 >> 2] == 0x8f0000f0ul);
    AUDIOCHECK(regs[0x05f78 >> 2] == 0x00010001ul);
    AUDIOCHECK(regs[0x05f84 >> 2] == 0x07070701ul);
    AUDIOCHECK(regs[0x05fe8 >> 2] == 0x0000fffful);
    AUDIOCHECK(regs[0x11400 >> 2] == 0x01003100ul);
    AUDIOCHECK(regs[0x1140c >> 2] == 0x0000001ful);
    AUDIOCHECK(regs[0x11430 >> 2] == 0x00000001ul);
    AUDIOCHECK(regs[0x11438 >> 2] == 0x00030010ul);
    AUDIOCHECK(regs[0x1143c >> 2] == 0x00001100ul);
    AUDIOCHECK(regs[0x11440 >> 2] == 0x00000031ul);
    AUDIOCHECK(regs[0x11444 >> 2] == 0x00000033ul);
    AUDIOCHECK(regs[0x11448 >> 2] == 0x00000002ul);
    AUDIOCHECK(regs[0x11458 >> 2] == 0x00000004ul);
    AUDIOCHECK(regs[0x1145c >> 2] == 0x0000ff00ul);
    AUDIOCHECK(regs[0x11484 >> 2] == 0x00281033ul);
    AUDIOCHECK(regs[0x11488 >> 2] == 0x00000004ul);
    AUDIOCHECK(regs[0x11490 >> 2] == 0x02000000ul);
    AUDIOCHECK(regs[0x114dc >> 2] == 0x1220a000ul);
    AUDIOCHECK(regs[0x114e0 >> 2] == 0x00001000ul);
    AUDIOCHECK(regs[0x114e4 >> 2] == 0x14244000ul);
    AUDIOCHECK(regs[0x114e8 >> 2] == 0x00001880ul);
    AUDIOCHECK(regs[0x114ec >> 2] == 0x1220a000ul);
    AUDIOCHECK(regs[0x114f0 >> 2] == 0x00001800ul);
    AUDIOCHECK(regs[0x11504 >> 2] == 0x00100000ul);
    AUDIOCHECK(regs[0x11508 >> 2] == 0x00200000ul);
    AUDIOCHECK(regs[0x11520 >> 2] == 0x00876543ul);
    AUDIOCHECK(regs[0x1152c >> 2] == 0x04000801ul);
    AUDIOCHECK(regs[0x11534 >> 2] == 0x00000080ul);
    AUDIOCHECK(regs[0x1160c >> 2] == 0x00000000ul);

    /* The mute is set first and cleared before the enables. */
    AUDIOCHECK(ops[0].offset == 0x11458ul && ops[0].set == 1ul);

    /* Already HDMI: the encoder-mode switch is left out. */
    AUDIOCHECK(v9x_eg_audio_build(3u, 0x01003100ul, &sink, timing, ops) ==
               (v9x_u16)(count - 5u));
    AUDIOCHECK(v9x_eg_audio_build(6u, 0x01002100ul, &sink, timing, ops) ==
               0u);
}

unsigned int v9x_run_display_audio_tests(void)
{
    audio_failures = 0u;
    test_cea_parse();
    test_timings();
    test_pll_timing();
    test_eg_pll();
    test_dto_and_avi();
    test_eg_list();
    return audio_failures;
}
