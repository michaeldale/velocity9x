#include <stdio.h>
#include <string.h>

#include "velocity9x/intel_gma.h"

static unsigned int failures = 0u;

#define CHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #expression); \
        ++failures; \
    } \
} while (0)

static void make_native_snapshot(struct v9x_i9xx_mmio_snapshot *snapshot)
{
    memset(snapshot, 0, sizeof(*snapshot));
    snapshot->pgtbl_ctl = 0x7f840001ul;
    snapshot->pipe[1].pipe_conf = V9X_I9XX_PIPECONF_ENABLE;
    snapshot->pipe[1].htotal = ((v9x_u32)(1344u - 1u) << 16) | (1024u - 1u);
    snapshot->pipe[1].vtotal = ((v9x_u32)(672u - 1u) << 16) | (576u - 1u);
    snapshot->pipe[1].pipe_src = ((v9x_u32)(1024u - 1u) << 16) | (576u - 1u);
    snapshot->pipe[1].plane_control = V9X_I9XX_DSPCNTR_ENABLE |
                                      (5ul << 26) | (1ul << 24);
    snapshot->pipe[1].plane_address = 0x00100000ul;
    snapshot->pipe[1].plane_stride = 2048ul;
}

static void test_native_pipe_b(void)
{
    struct v9x_i9xx_mmio_snapshot first;
    struct v9x_i9xx_mmio_snapshot second;
    struct v9x_i9xx_mode_expectation expected;
    struct v9x_i9xx_fingerprint result;
    v9x_u16 all = V9X_I9XX_FP_STABLE | V9X_I9XX_FP_NONTRIVIAL |
                  V9X_I9XX_FP_LIVE_PIPE | V9X_I9XX_FP_TIMING_VALID |
                  V9X_I9XX_FP_SOURCE_MATCH | V9X_I9XX_FP_PLANE_MATCH |
                  V9X_I9XX_FP_RING_QUIESCENT;
    v9x_u16 phase1 = all & (v9x_u16)~V9X_I9XX_FP_RING_QUIESCENT;

    CHECK(V9X_I9XX_FP_PHASE1_REQUIRED == phase1);

    make_native_snapshot(&first);
    second = first;
    expected.width = 1024u;
    expected.height = 576u;
    expected.bits_per_pixel = 16u;
    expected.pitch_bytes = 2048u;
    expected.gmadr_aperture_bytes = 256ul * 1024ul * 1024ul;

    CHECK(v9x_i9xx_analyze_fingerprint(&first, &second, &expected, &result) ==
          V9X_STATUS_OK);
    CHECK(result.flags == all);
    CHECK(result.live_pipe == 1u);
    CHECK(result.timing_width == 1024u && result.total_width == 1344u);
    CHECK(result.timing_height == 576u && result.total_height == 672u);
    CHECK(result.source_width == 1024u && result.source_height == 576u);
    CHECK(result.plane_bits_per_pixel == 16u);
    CHECK(result.plane_stride == 2048u);
    CHECK(result.plane_address == 0x00100000ul);
}

/* Gen3 has a free plane-to-pipe mapping and mobile VBIOS commonly drives the
 * LVDS on pipe B through plane A. The decoder must pair the enabled pipe with
 * whichever enabled plane selects it, not assume plane N belongs to pipe N. */
static void test_plane_a_on_pipe_b(void)
{
    struct v9x_i9xx_mmio_snapshot first;
    struct v9x_i9xx_mmio_snapshot second;
    struct v9x_i9xx_mode_expectation expected;
    struct v9x_i9xx_fingerprint result;

    make_native_snapshot(&first);
    /* Move the plane registers to plane A, still selecting pipe B (1 << 24);
     * pipe B keeps its timing and PIPECONF; plane B is left disabled. */
    first.pipe[0].plane_control = first.pipe[1].plane_control;
    first.pipe[0].plane_address = first.pipe[1].plane_address;
    first.pipe[0].plane_stride = first.pipe[1].plane_stride;
    first.pipe[1].plane_control = 0ul;
    first.pipe[1].plane_address = 0ul;
    first.pipe[1].plane_stride = 0ul;
    second = first;
    expected.width = 1024u;
    expected.height = 576u;
    expected.bits_per_pixel = 16u;
    expected.pitch_bytes = 2048u;
    expected.gmadr_aperture_bytes = 256ul * 1024ul * 1024ul;

    CHECK(v9x_i9xx_analyze_fingerprint(&first, &second, &expected, &result) ==
          V9X_STATUS_OK);
    CHECK(result.live_pipe == 1u);
    CHECK((result.flags & V9X_I9XX_FP_PHASE1_REQUIRED) ==
          V9X_I9XX_FP_PHASE1_REQUIRED);
    CHECK(result.live_plane == 0u);
    CHECK(result.timing_width == 1024u && result.source_height == 576u);
    CHECK(result.plane_bits_per_pixel == 16u);
    CHECK(result.plane_stride == 2048u);
    CHECK(result.plane_address == 0x00100000ul);
}

/* GitHub issue 56's desktop 915GV: its BIOS leaves both pipes on. Plane A
 * feeds pipe A and the monitor; pipe B idles at 640x480 with plane B off. The
 * values are the machine's own INTELMM.TXT (docs\decisions\
 * 2026-12-16-915gv-second-pipe-declined-every-flip.md). */
static void test_second_pipe_without_a_plane(void)
{
    struct v9x_i9xx_mmio_snapshot first;
    struct v9x_i9xx_mmio_snapshot second;
    struct v9x_i9xx_mode_expectation expected;
    struct v9x_i9xx_fingerprint result;

    memset(&first, 0, sizeof(first));
    first.pgtbl_ctl = 0xcffc0001ul;
    first.pipe[0].pipe_conf = 0x80000000ul;
    first.pipe[0].htotal = 0x069704fful;
    first.pipe[0].vtotal = 0x042903fful;
    first.pipe[0].pipe_src = 0x04ff03fful;
    first.pipe[0].plane_control = 0x98000000ul;
    first.pipe[0].plane_stride = 0x00001400ul;
    first.pipe[1].pipe_conf = 0x80000000ul;
    first.pipe[1].htotal = 0x031f027ful;
    first.pipe[1].vtotal = 0x020c01dful;
    first.pipe[1].pipe_src = 0x027f01dful;
    first.pipe[1].plane_control = 0x01000000ul;
    second = first;
    expected.width = 1280u;
    expected.height = 1024u;
    expected.bits_per_pixel = 32u;
    expected.pitch_bytes = 5120u;
    expected.gmadr_aperture_bytes = 8060928ul;

    CHECK(v9x_i9xx_analyze_fingerprint(&first, &second, &expected, &result) ==
          V9X_STATUS_OK);
    CHECK(result.live_pipe == 0u && result.live_plane == 0u);
    CHECK((result.flags & V9X_I9XX_FP_PHASE1_REQUIRED) ==
          V9X_I9XX_FP_PHASE1_REQUIRED);
    CHECK(result.timing_width == 1280u && result.total_height == 1066u);

    /* Both planes on the one pipe: which of them shows is not known. */
    first.pipe[1].plane_control = first.pipe[0].plane_control;
    second = first;
    CHECK(v9x_i9xx_analyze_fingerprint(&first, &second, &expected, &result) ==
          V9X_STATUS_OK);
    CHECK(result.live_pipe == V9X_I9XX_PIPE_NONE);

    /* The only enabled plane is routed to a pipe that is off. */
    first.pipe[1].plane_control = 0x01000000ul;
    first.pipe[0].pipe_conf = 0ul;
    second = first;
    CHECK(v9x_i9xx_analyze_fingerprint(&first, &second, &expected, &result) ==
          V9X_STATUS_OK);
    CHECK(result.live_pipe == V9X_I9XX_PIPE_NONE);
}

static void test_deltas_and_contradictions(void)
{
    struct v9x_i9xx_mmio_snapshot first;
    struct v9x_i9xx_mmio_snapshot second;
    struct v9x_i9xx_mode_expectation expected;
    struct v9x_i9xx_fingerprint result;

    make_native_snapshot(&first);
    second = first;
    second.ring_head = 8ul;
    expected.width = 640u;
    expected.height = 480u;
    expected.bits_per_pixel = 8u;
    expected.pitch_bytes = 640u;
    expected.gmadr_aperture_bytes = 0x00080000ul;

    CHECK(v9x_i9xx_analyze_fingerprint(&first, &second, &expected, &result) ==
          V9X_STATUS_OK);
    CHECK((result.flags & V9X_I9XX_FP_STABLE) == 0u);
    CHECK((result.flags & V9X_I9XX_FP_SOURCE_MATCH) == 0u);
    CHECK((result.flags & V9X_I9XX_FP_PLANE_MATCH) == 0u);
    CHECK((result.flags & V9X_I9XX_FP_RING_QUIESCENT) != 0u);

    first.ring_ctl = V9X_I9XX_RING_CTL_VALID;
    second = first;
    CHECK(v9x_i9xx_analyze_fingerprint(&first, &second, &expected, &result) ==
          V9X_STATUS_OK);
    CHECK((result.flags & V9X_I9XX_FP_RING_QUIESCENT) == 0u);
}

static void test_refusals_and_ambiguity(void)
{
    struct v9x_i9xx_mmio_snapshot first;
    struct v9x_i9xx_mmio_snapshot second;
    struct v9x_i9xx_mode_expectation expected;
    struct v9x_i9xx_fingerprint result;

    make_native_snapshot(&first);
    second = first;
    expected.width = 1024u;
    expected.height = 576u;
    expected.bits_per_pixel = 16u;
    expected.pitch_bytes = 2048u;
    expected.gmadr_aperture_bytes = 256ul * 1024ul * 1024ul;

    first.pipe[0] = first.pipe[1];
    first.pipe[0].plane_control &= ~V9X_I9XX_DSPCNTR_PIPE_MASK;
    second = first;
    CHECK(v9x_i9xx_analyze_fingerprint(&first, &second, &expected, &result) ==
          V9X_STATUS_OK);
    CHECK(result.live_pipe == V9X_I9XX_PIPE_NONE);
    CHECK((result.flags & V9X_I9XX_FP_LIVE_PIPE) == 0u);

    memset(&first, 0, sizeof(first));
    second = first;
    CHECK(v9x_i9xx_analyze_fingerprint(&first, &second, &expected, &result) ==
          V9X_STATUS_OK);
    CHECK((result.flags & V9X_I9XX_FP_NONTRIVIAL) == 0u);

    CHECK(v9x_i9xx_analyze_fingerprint(0, &second, &expected, &result) ==
          V9X_STATUS_INVALID_ARGUMENT);
    expected.gmadr_aperture_bytes = 0ul;
    CHECK(v9x_i9xx_analyze_fingerprint(&first, &second, &expected, &result) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/*
 * The scanline summary: what a sweeping counter and a stuck one look like,
 * and the split frame counter composed and wrapped.
 *
 * Added with the flip work of 2026-09-17. The HAL feeds raw register values
 * once per boot; a capture then says whether the pipe's line counter moved.
 * The masks matter because the DSL register's upper bits and FRAMEPIXEL's
 * low 24 bits carry other things, and a summary that counted them would
 * report a sweep on a pipe that was off.
 */
static void test_scanline_summary(void)
{
    struct v9x_i9xx_scan_summary summary;
    v9x_u32 line;

    /* Empty. */
    v9x_i9xx_scan_begin(&summary);
    CHECK(summary.samples == 0ul);
    CHECK(v9x_i9xx_scan_frames(&summary) == 0ul);
    v9x_i9xx_scan_begin(0);
    v9x_i9xx_scan_feed(0, 1ul, 2ul, 3ul);
    CHECK(v9x_i9xx_scan_frames(0) == 0ul);

    /* A stuck register: one sample's worth of range, no changes, whatever
     * constant it reads. Zero is the dead-window case; 0x1a5 is a register
     * that reads back something and never moves. */
    v9x_i9xx_scan_begin(&summary);
    for (line = 0ul; line < 100ul; ++line) {
        v9x_i9xx_scan_feed(&summary, 0x000001a5ul, 0ul, 0ul);
    }
    CHECK(summary.samples == 100ul);
    CHECK(summary.line_min == 0x1a5ul);
    CHECK(summary.line_max == 0x1a5ul);
    CHECK(summary.line_changes == 0ul);
    CHECK(v9x_i9xx_scan_frames(&summary) == 0ul);

    /* A sweep: 0..623 twice (a 576-line panel with blanking), every reading
     * different from the last, range the whole sweep. Upper DSL bits set to
     * garbage that the mask must drop. */
    v9x_i9xx_scan_begin(&summary);
    for (line = 0ul; line < 1248ul; ++line) {
        v9x_i9xx_scan_feed(&summary, 0xdead0000ul | (line % 624ul),
                           0ul, 0ul);
    }
    CHECK(summary.samples == 1248ul);
    CHECK(summary.line_min == 0ul);
    CHECK(summary.line_max == 623ul);
    CHECK(summary.line_changes == 1247ul);

    /* Repeated readings within a sweep count once per change, not per
     * sample: 0,0,0,1,1,2 is two changes. */
    v9x_i9xx_scan_begin(&summary);
    v9x_i9xx_scan_feed(&summary, 0ul, 0ul, 0ul);
    v9x_i9xx_scan_feed(&summary, 0ul, 0ul, 0ul);
    v9x_i9xx_scan_feed(&summary, 0ul, 0ul, 0ul);
    v9x_i9xx_scan_feed(&summary, 1ul, 0ul, 0ul);
    v9x_i9xx_scan_feed(&summary, 1ul, 0ul, 0ul);
    v9x_i9xx_scan_feed(&summary, 2ul, 0ul, 0ul);
    CHECK(summary.line_changes == 2ul);

    /* The frame counter: high 16 in FRAMEHIGH, low 8 in FRAMEPIXEL's top
     * byte, pixel bits ignored. 0x1234 : 0x56 is frame 0x123456. */
    v9x_i9xx_scan_begin(&summary);
    v9x_i9xx_scan_feed(&summary, 0ul, 0xffff1234ul, 0x56abcdeful);
    CHECK(summary.frame_first == 0x123456ul);
    CHECK(summary.frame_last == 0x123456ul);
    CHECK(v9x_i9xx_scan_frames(&summary) == 0ul);
    v9x_i9xx_scan_feed(&summary, 0ul, 0x00001234ul, 0x59000000ul);
    CHECK(v9x_i9xx_scan_frames(&summary) == 3ul);

    /*
     * Where the frame counter ticks, in line units. A sweep 0..671 with the
     * counter stepping as the line passes 576 records 576, once, from the
     * first tick; a run with no tick records nothing.
     */
    v9x_i9xx_scan_begin(&summary);
    for (line = 0ul; line < 1344ul; ++line) {
        v9x_u32 l = line % 672ul;
        v9x_u32 frames = (line >= 576ul ? 1ul : 0ul) +
                         (line >= 1248ul ? 1ul : 0ul);

        v9x_i9xx_scan_feed(&summary, l, 0ul, frames << 24);
    }
    CHECK(summary.tick_seen == 1ul);
    CHECK(summary.tick_line == 576ul);
    CHECK(v9x_i9xx_scan_frames(&summary) == 2ul);
    v9x_i9xx_scan_begin(&summary);
    for (line = 0ul; line < 100ul; ++line) {
        v9x_i9xx_scan_feed(&summary, line, 0ul, 0ul);
    }
    CHECK(summary.tick_seen == 0ul);
    CHECK(summary.tick_line == 0ul);

    /* And its 24-bit wrap: from 0xfffffe to 0x000001 is three frames. */
    v9x_i9xx_scan_begin(&summary);
    v9x_i9xx_scan_feed(&summary, 0ul, 0x0000fffful, 0xfe000000ul);
    v9x_i9xx_scan_feed(&summary, 0ul, 0x00000000ul, 0x01000000ul);
    CHECK(v9x_i9xx_scan_frames(&summary) == 3ul);
}

unsigned int v9x_run_i9xx_mmio_tests(void)
{
    failures = 0u;
    test_native_pipe_b();
    test_plane_a_on_pipe_b();
    test_second_pipe_without_a_plane();
    test_deltas_and_contradictions();
    test_refusals_and_ambiguity();
    test_scanline_summary();
    return failures;
}
