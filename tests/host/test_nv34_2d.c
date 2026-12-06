#include <stdio.h>
#include <string.h>

#include "velocity9x/nv34_2d.h"

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

#define VRAM_128M   0x08000000ul
#define PUSH_AT     0x00ff0000ul

/* The last step of a kind at an offset, or 0 if none. */
static const struct v9x_nv34_step *find_step(
    const struct v9x_nv34_setup *setup, unsigned long kind,
    unsigned long offset)
{
    const struct v9x_nv34_step *found = 0;
    unsigned long i;

    for (i = 0ul; i < setup->step_count; ++i) {
        if (setup->steps[i].kind == kind && setup->steps[i].offset == offset) {
            found = &setup->steps[i];
        }
    }
    return found;
}

/*
 * The bring-up for the measured card: nv_hw.c's NV_ARCH_30 sequence as the
 * Phase 4 probe ran it on M-28DFMK
 * (docs\decisions\2026-12-06-nv34-2d-engine-writes.md), with the push
 * buffer's DMA object at the driver's reserve instead of the top of memory.
 */
static void test_setup(void)
{
    static struct v9x_nv34_setup setup;
    const struct v9x_nv34_step *step;

    CHECK(v9x_nv34_build_setup(VRAM_128M, PUSH_AT, &setup) == V9X_STATUS_OK);
    CHECK(setup.step_count == 196ul);

    /* PMC first: interrupts off, then the PFIFO/PGRAPH toggle. */
    CHECK(setup.steps[0].kind == V9X_NV34_STEP_WRITE &&
          setup.steps[0].offset == 0x000140ul && setup.steps[0].value == 0ul);
    CHECK(setup.steps[1].offset == V9X_NV34_PMC_ENABLE &&
          setup.steps[1].value == 0xffff00fful);
    CHECK(setup.steps[2].offset == V9X_NV34_PMC_ENABLE &&
          setup.steps[2].value == 0xfffffffful);

    /* Tile region 7's limit: the whole memory. */
    step = find_step(&setup, V9X_NV34_STEP_WRITE, 0x1002b4ul);
    CHECK(step != 0 && step->value == VRAM_128M - 1ul);

    /* RAMHT's first and last entries, at instance 10000h. */
    step = find_step(&setup, V9X_NV34_STEP_PRAMIN, 0x010000ul);
    CHECK(step != 0 && step->value == V9X_NV34_RAMHT_FIRST);
    step = find_step(&setup, V9X_NV34_STEP_PRAMIN, 0x01003cul);
    CHECK(step != 0 && step->value == 0x80011208ul);

    /* The whole-memory DMA object's limit, the blit class, and the push
     * buffer's DMA object at the reserve. */
    step = find_step(&setup, V9X_NV34_STEP_PRAMIN, 0x012004ul);
    CHECK(step != 0 && step->value == VRAM_128M - 1ul);
    step = find_step(&setup, V9X_NV34_STEP_PRAMIN, 0x012060ul);
    CHECK(step != 0 && step->value == 0x0100809ful);
    step = find_step(&setup, V9X_NV34_STEP_PRAMIN,
                     V9X_NV34_PUSH_DMA_INSTANCE);
    CHECK(step != 0 && step->value == V9X_NV34_PUSH_DMA_CLASS);
    step = find_step(&setup, V9X_NV34_STEP_PRAMIN, 0x012094ul);
    CHECK(step != 0 && step->value == 0x00007ffful);
    step = find_step(&setup, V9X_NV34_STEP_PRAMIN, 0x012098ul);
    CHECK(step != 0 && step->value == (PUSH_AT | 2ul));

    /* PGRAPH 710h read-modified, NV30 values, the tile copies. */
    step = find_step(&setup, V9X_NV34_STEP_MODIFY, 0x400710ul);
    CHECK(step != 0 && step->value == 0x0007ff00ul &&
          step->mask == 0x00020100ul);
    step = find_step(&setup, V9X_NV34_STEP_WRITE, 0x400b88ul);
    CHECK(step != 0 && step->value == 0x62ff007ful);
    step = find_step(&setup, V9X_NV34_STEP_COPY, 0x40697cul);
    CHECK(step != 0 && step->value == 0x1002bcul);
    step = find_step(&setup, V9X_NV34_STEP_WRITE, 0x400868ul);
    CHECK(step != 0 && step->value == VRAM_128M - 1ul);

    /* PFIFO: the values the hold check reads, and caches on last. */
    step = find_step(&setup, V9X_NV34_STEP_WRITE, V9X_NV34_PFIFO_RAMHT);
    CHECK(step != 0 && step->value == V9X_NV34_RAMHT_VALUE);
    step = find_step(&setup, V9X_NV34_STEP_WRITE, V9X_NV34_CACHE1_PUSH1);
    CHECK(step != 0 && step->value == V9X_NV34_PUSH1_VALUE);
    step = find_step(&setup, V9X_NV34_STEP_WRITE, V9X_NV34_CACHE1_DMA_INST);
    CHECK(step != 0 && step->value == V9X_NV34_DMA_INST_VALUE);
    CHECK(setup.steps[setup.step_count - 1ul].offset == 0x002500ul &&
          setup.steps[setup.step_count - 1ul].value == 1ul);

    /* The opening: eight skips, eight binds, pattern, ROP, clip. */
    CHECK(setup.opening_count == 34ul);
    CHECK(setup.opening[0] == 0ul && setup.opening[7] == 0ul);
    CHECK(setup.opening[8] == 0x00040000ul &&
          setup.opening[9] == 0x80000010ul);
    CHECK(setup.opening[22] == 0x0004e000ul &&
          setup.opening[23] == 0x80000017ul);
    CHECK(setup.opening[24] == 0x00104310ul);
    CHECK(setup.opening[29] == 0x00042300ul && setup.opening[30] == 0xccul);
    CHECK(setup.opening[31] == 0x00086300ul &&
          setup.opening[33] == 0x7fff7ffful);
}

static void test_setup_refusals(void)
{
    static struct v9x_nv34_setup setup;

    CHECK(v9x_nv34_build_setup(VRAM_128M, PUSH_AT + 4ul, &setup) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_nv34_build_setup(VRAM_128M, VRAM_128M - 0x1000ul, &setup) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_nv34_build_setup(0ul, 0ul, &setup) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_nv34_build_setup(VRAM_128M, PUSH_AT, 0) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/* Fill A of the probe at 16 bpp, in this builder's words. */
static void test_fill(void)
{
    struct v9x_nv34_fill fill;
    struct v9x_nv34_op op;

    memset(&fill, 0, sizeof(fill));
    fill.limit_bytes = PUSH_AT;
    fill.target_offset = 0x00800000ul;
    fill.pitch_bytes = 1024ul;
    fill.bytes_per_pixel = 2ul;
    fill.left = 8ul;
    fill.top = 2ul;
    fill.width = 40ul;
    fill.height = 5ul;
    fill.color = 0x7c1ful;
    CHECK(v9x_nv34_build_fill(&fill, &op) == V9X_STATUS_OK);
    CHECK(op.count == 12ul);
    CHECK(op.words[0] == 0x00100300ul);   /* surface, 4 methods */
    CHECK(op.words[1] == 4ul);            /* R5G6B5             */
    CHECK(op.words[2] == 0x04000400ul);
    CHECK(op.words[3] == 0x00800000ul && op.words[4] == 0x00800000ul);
    CHECK(op.words[5] == 0x0004c300ul && op.words[6] == 1ul);
    CHECK(op.words[7] == 0x0004c3fcul && op.words[8] == 0x7c1ful);
    CHECK(op.words[9] == 0x0008c400ul);
    CHECK(op.words[10] == 0x00080002ul);  /* x << 16 | y */
    CHECK(op.words[11] == 0x00280005ul);  /* w << 16 | h */

    fill.bytes_per_pixel = 1ul;
    CHECK(v9x_nv34_build_fill(&fill, &op) == V9X_STATUS_OK);
    CHECK(op.words[1] == 1ul && op.words[6] == 3ul);
    /* 32 bpp: format 6 writes the top byte 00, format 0Ah writes FF
     * (measured); any other top byte goes to the CPU. */
    fill.bytes_per_pixel = 4ul;
    fill.color = 0x00123456ul;
    CHECK(v9x_nv34_build_fill(&fill, &op) == V9X_STATUS_OK);
    CHECK(op.words[1] == 6ul && op.words[6] == 3ul);
    fill.color = 0xff123456ul;
    CHECK(v9x_nv34_build_fill(&fill, &op) == V9X_STATUS_OK);
    CHECK(op.words[1] == 0x0aul && op.words[8] == 0xff123456ul);
    fill.color = 0x80123456ul;
    CHECK(v9x_nv34_build_fill(&fill, &op) == V9X_STATUS_UNSUPPORTED);
}

static void test_fill_refusals(void)
{
    struct v9x_nv34_fill fill;
    struct v9x_nv34_fill bad;
    struct v9x_nv34_op op;

    memset(&fill, 0, sizeof(fill));
    fill.limit_bytes = 0x00100000ul;
    fill.target_offset = 0ul;
    fill.pitch_bytes = 1280ul;
    fill.bytes_per_pixel = 1ul;
    fill.width = 1280ul;
    fill.height = 819ul;      /* 1280 x 819 = 1048320, just inside */
    CHECK(v9x_nv34_build_fill(&fill, &op) == V9X_STATUS_OK);

    bad = fill;
    bad.height = 820ul;       /* past the limit */
    CHECK(v9x_nv34_build_fill(&bad, &op) == V9X_STATUS_UNSUPPORTED);
    bad = fill;
    bad.bytes_per_pixel = 3ul;
    CHECK(v9x_nv34_build_fill(&bad, &op) == V9X_STATUS_UNSUPPORTED);
    bad = fill;
    bad.pitch_bytes = 800ul;  /* not a multiple of 64 */
    bad.width = 800ul;
    bad.height = 10ul;
    CHECK(v9x_nv34_build_fill(&bad, &op) == V9X_STATUS_UNSUPPORTED);
    bad = fill;
    bad.target_offset = 0x20ul;
    bad.height = 10ul;
    CHECK(v9x_nv34_build_fill(&bad, &op) == V9X_STATUS_UNSUPPORTED);
    bad = fill;
    bad.width = 0ul;
    CHECK(v9x_nv34_build_fill(&bad, &op) == V9X_STATUS_UNSUPPORTED);
    bad = fill;
    bad.left = 1ul;           /* one pixel past the pitch */
    CHECK(v9x_nv34_build_fill(&bad, &op) == V9X_STATUS_UNSUPPORTED);
}

static void test_copy(void)
{
    struct v9x_nv34_copy copy;
    struct v9x_nv34_op op;

    memset(&copy, 0, sizeof(copy));
    copy.limit_bytes = PUSH_AT;
    copy.source_offset = 0x00800000ul;
    copy.source_pitch_bytes = 1024ul;
    copy.destination_offset = 0x00800000ul;
    copy.destination_pitch_bytes = 1024ul;
    copy.bytes_per_pixel = 4ul;
    copy.source_left = 4ul;
    copy.source_top = 100ul;
    copy.destination_left = 120ul;
    copy.destination_top = 1ul;
    copy.width = 80ul;
    copy.height = 7ul;
    CHECK(v9x_nv34_build_copy(&copy, &op) == V9X_STATUS_OK);
    CHECK(op.count == 9ul);
    /* 32 bpp copies in A8R8G8B8, which keeps the top byte (measured). */
    CHECK(op.words[0] == 0x00100300ul && op.words[1] == 0x0aul);
    CHECK(op.words[2] == 0x04000400ul);
    CHECK(op.words[5] == 0x000ca300ul);
    CHECK(op.words[6] == 0x00640004ul);   /* y << 16 | x */
    CHECK(op.words[7] == 0x00010078ul);
    CHECK(op.words[8] == 0x00070050ul);   /* h << 16 | w */

    /* Overlap within one surface is the engine's (V9XN34WR /overlap). */
    copy.source_top = 1ul;
    copy.destination_left = 6ul;
    CHECK(v9x_nv34_build_copy(&copy, &op) == V9X_STATUS_OK);
    CHECK(op.words[7] == 0x00010006ul);

    /* Overlapping spans between surfaces of different offset: refused. */
    copy.destination_offset = 0x00800040ul;
    CHECK(v9x_nv34_build_copy(&copy, &op) == V9X_STATUS_UNSUPPORTED);
    copy.destination_offset = 0x00800000ul;
    copy.destination_left = 120ul;

    /* Separate surfaces with their own pitches. */
    copy.source_offset = 0x00400000ul;
    copy.source_pitch_bytes = 512ul;
    copy.source_left = 0ul;
    CHECK(v9x_nv34_build_copy(&copy, &op) == V9X_STATUS_OK);
    CHECK(op.words[2] == (512ul | (1024ul << 16)));
    CHECK(op.words[3] == 0x00400000ul && op.words[4] == 0x00800000ul);
}

unsigned int v9x_run_nv34_2d_tests(void)
{
    failures = 0u;
    test_setup();
    test_setup_refusals();
    test_fill();
    test_fill_refusals();
    test_copy();
    return failures;
}
