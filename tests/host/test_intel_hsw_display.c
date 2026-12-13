#include <stdio.h>

#include "velocity9x/intel_hsw_display.h"

static unsigned int failures = 0u;

#define CHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #expression); \
        ++failures; \
    } \
} while (0)

/*
 * The offset split, worked by hand. 3DMark 99's back buffer at 800x600x16,
 * D3dTargetOffset 001D4C00h (boot 15): page 001D4000h, rest C00h = 3072
 * bytes, x 1536. The /flip probe's row 383 at pitch 2112: C57C0h, page
 * C5000h, rest 7C0h, x 992 at 16 bpp, 496 at 32.
 */
static void test_plane_split(void)
{
    v9x_u32 surf = 0xfffffffful;
    v9x_u32 offset = 0xfffffffful;

    CHECK(v9x_intel_hsw_plane_split(0x001d4c00ul, 2ul, &surf, &offset) ==
          V9X_STATUS_OK);
    CHECK(surf == 0x001d4000ul && offset == 1536ul);
    CHECK(v9x_intel_hsw_plane_split(0x000c57c0ul, 2ul, &surf, &offset) ==
          V9X_STATUS_OK);
    CHECK(surf == 0x000c5000ul && offset == 992ul);
    CHECK(v9x_intel_hsw_plane_split(0x000c57c0ul, 4ul, &surf, &offset) ==
          V9X_STATUS_OK);
    CHECK(surf == 0x000c5000ul && offset == 496ul);
    /* The desktop, and a page-aligned buffer: x 0. */
    CHECK(v9x_intel_hsw_plane_split(0ul, 2ul, &surf, &offset) ==
          V9X_STATUS_OK);
    CHECK(surf == 0ul && offset == 0ul);
    CHECK(v9x_intel_hsw_plane_split(0x00200000ul, 1ul, &surf, &offset) ==
          V9X_STATUS_OK);
    CHECK(surf == 0x00200000ul && offset == 0ul);
    /* 8 bpp: every byte is a pixel, the largest x is FFFh. */
    CHECK(v9x_intel_hsw_plane_split(0x00001ffful, 1ul, &surf, &offset) ==
          V9X_STATUS_OK);
    CHECK(surf == 0x00001000ul && offset == 0x0ffful);

    /* Not a whole pixel, or not a depth the plane scans: refused, and the
     * outputs are not written. */
    surf = 0x12345678ul;
    offset = 0x9abcdef0ul;
    CHECK(v9x_intel_hsw_plane_split(0x00001001ul, 2ul, &surf, &offset) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_plane_split(0x00001002ul, 4ul, &surf, &offset) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_plane_split(0x00001000ul, 3ul, &surf, &offset) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(surf == 0x12345678ul && offset == 0x9abcdef0ul);
    CHECK(v9x_intel_hsw_plane_split(0ul, 2ul, 0, &offset) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/* Boot 14's words: PIPEACONF C0000010h, DSPACNTR C8000000h. */
static void test_scanout_live(void)
{
    CHECK(v9x_intel_hsw_scanout_live(0xc0000010ul, 0xc8000000ul));
    /* Enabled but not running, not enabled, or the plane off. */
    CHECK(!v9x_intel_hsw_scanout_live(0x80000010ul, 0xc8000000ul));
    CHECK(!v9x_intel_hsw_scanout_live(0x40000010ul, 0xc8000000ul));
    CHECK(!v9x_intel_hsw_scanout_live(0xc0000010ul, 0x48000000ul));
}

/*
 * Boot 14's TRANS_VTOTAL_A, 020C01DFh: vactive 480, vtotal 525. PIPEADSL
 * reads one line behind the beam (i915's scanline_offset 1 on DDI parts;
 * the /flip probe, boot 16, saw the latch at DSL 767 of a 768-line mode),
 * so DSL vactive - 1 is the first blank line.
 */
static void test_in_vblank(void)
{
    CHECK(!v9x_intel_hsw_in_vblank(0ul, 0x020c01dful));
    CHECK(!v9x_intel_hsw_in_vblank(478ul, 0x020c01dful));
    CHECK(v9x_intel_hsw_in_vblank(479ul, 0x020c01dful));
    CHECK(v9x_intel_hsw_in_vblank(523ul, 0x020c01dful));
    /* The last blank line reads vtotal - 2; vtotal - 1 is the beam on line
     * 0 again, which is active. */
    CHECK(v9x_intel_hsw_in_vblank(523ul, 0x020c01dful));
    CHECK(!v9x_intel_hsw_in_vblank(524ul, 0x020c01dful));
    /* Boot 16's 1024x768 timing, 032502FFh: the latch line. */
    CHECK(v9x_intel_hsw_in_vblank(767ul, 0x032502fful));
    CHECK(!v9x_intel_hsw_in_vblank(766ul, 0x032502fful));
    /* Bits above the line field are not the line. */
    CHECK(!v9x_intel_hsw_in_vblank(0x80000010ul, 0x020c01dful));
}

/*
 * Ivy Bridge's split, worked by hand: the same pages as Haswell's, the rest
 * in bytes for PRI_LINOFF rather than pixels for DSPOFFSET. 3DMark 99's back
 * buffer at 800x600x16 (001D4C00h): page 001D4000h, LINOFF C00h, where
 * Haswell writes x 1536. An 800x600x16 back buffer straight after the front
 * (960000 = EA600h): page EA000h, LINOFF 600h. W9QI4E14's 640x480 back
 * buffers at 8, 16 and 32 bpp (4B000h, 96000h, 12C000h) are page-aligned:
 * LINOFF 0, which is the value the BIOS left (boot 6's read-only capture).
 */
static void test_ivb_plane_split(void)
{
    v9x_u32 surf = 0xfffffffful;
    v9x_u32 linoff = 0xfffffffful;

    CHECK(v9x_intel_ivb_plane_split(0x001d4c00ul, 2ul, &surf, &linoff) ==
          V9X_STATUS_OK);
    CHECK(surf == 0x001d4000ul && linoff == 0x00000c00ul);
    CHECK(v9x_intel_ivb_plane_split(0x000ea600ul, 2ul, &surf, &linoff) ==
          V9X_STATUS_OK);
    CHECK(surf == 0x000ea000ul && linoff == 0x00000600ul);
    CHECK(v9x_intel_ivb_plane_split(0x0004b000ul, 1ul, &surf, &linoff) ==
          V9X_STATUS_OK);
    CHECK(surf == 0x0004b000ul && linoff == 0ul);
    CHECK(v9x_intel_ivb_plane_split(0x00096000ul, 2ul, &surf, &linoff) ==
          V9X_STATUS_OK);
    CHECK(surf == 0x00096000ul && linoff == 0ul);
    CHECK(v9x_intel_ivb_plane_split(0x0012c000ul, 4ul, &surf, &linoff) ==
          V9X_STATUS_OK);
    CHECK(surf == 0x0012c000ul && linoff == 0ul);
    /* 8 bpp: any byte is a pixel; the rest is up to FFFh, never more. */
    CHECK(v9x_intel_ivb_plane_split(0x00001ffful, 1ul, &surf, &linoff) ==
          V9X_STATUS_OK);
    CHECK(surf == 0x00001000ul && linoff == 0x0ffful);

    /* Not a whole pixel, or not a depth the plane scans: refused, and the
     * outputs are not written. */
    surf = 0x12345678ul;
    linoff = 0x9abcdef0ul;
    CHECK(v9x_intel_ivb_plane_split(0x00001001ul, 2ul, &surf, &linoff) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_ivb_plane_split(0x00001002ul, 4ul, &surf, &linoff) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_ivb_plane_split(0x00001000ul, 3ul, &surf, &linoff) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(surf == 0x12345678ul && linoff == 0x9abcdef0ul);
    CHECK(v9x_intel_ivb_plane_split(0ul, 2ul, &surf, 0) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/*
 * Which transcoder pipe A feeds, from TRANS_DDI_FUNC_CTL_EDP (bit 31
 * enable, 14:12 the input pipe; i915_reg.h as recalled, not measured on an
 * eDP Haswell: docs\issues\2026-12-13-haswell-edp-flips-declined.md). The
 * scanout then reads that transcoder's PIPECONF and VTOTAL.
 */
static void test_pipe_a_transcoder(void)
{
    v9x_u32 conf = 0ul;
    v9x_u32 vtotal = 0ul;

    /* The i5-4570's desktop: the eDP transcoder off, so transcoder A. */
    v9x_intel_hsw_pipe_a_transcoder(0ul, &conf, &vtotal);
    CHECK(conf == V9X_INTEL_HSW_PIPEACONF &&
          vtotal == V9X_INTEL_HSW_TRANS_VTOTAL_A);
    /* Enabled, fed by pipe A always on (0) or on/off (4): the eDP one. */
    v9x_intel_hsw_pipe_a_transcoder(0x80000000ul, &conf, &vtotal);
    CHECK(conf == V9X_INTEL_HSW_PIPECONF_EDP &&
          vtotal == V9X_INTEL_HSW_TRANS_VTOTAL_EDP);
    v9x_intel_hsw_pipe_a_transcoder(0x8a034000ul, &conf, &vtotal);
    CHECK(conf == V9X_INTEL_HSW_PIPECONF_EDP &&
          vtotal == V9X_INTEL_HSW_TRANS_VTOTAL_EDP);
    /* Fed by pipe B (5) or C (6): pipe A is on transcoder A. */
    v9x_intel_hsw_pipe_a_transcoder(0x80005000ul, &conf, &vtotal);
    CHECK(conf == V9X_INTEL_HSW_PIPEACONF &&
          vtotal == V9X_INTEL_HSW_TRANS_VTOTAL_A);
    v9x_intel_hsw_pipe_a_transcoder(0x80006000ul, &conf, &vtotal);
    CHECK(conf == V9X_INTEL_HSW_PIPEACONF &&
          vtotal == V9X_INTEL_HSW_TRANS_VTOTAL_A);
    /* Input A but not enabled: transcoder A. */
    v9x_intel_hsw_pipe_a_transcoder(0x00004000ul, &conf, &vtotal);
    CHECK(conf == V9X_INTEL_HSW_PIPEACONF &&
          vtotal == V9X_INTEL_HSW_TRANS_VTOTAL_A);
    /* An input value no Haswell defines (7): transcoder A, not a guess. */
    v9x_intel_hsw_pipe_a_transcoder(0x80007000ul, &conf, &vtotal);
    CHECK(conf == V9X_INTEL_HSW_PIPEACONF &&
          vtotal == V9X_INTEL_HSW_TRANS_VTOTAL_A);
}

unsigned int v9x_run_intel_hsw_display_tests(void)
{
    failures = 0u;
    test_plane_split();
    test_ivb_plane_split();
    test_scanout_live();
    test_in_vblank();
    test_pipe_a_transcoder();
    return failures;
}
