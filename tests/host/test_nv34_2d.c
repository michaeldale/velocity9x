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

/* A raster operation's request on a 1024-byte pitch at 8 MiB. */
static void rop_request(struct v9x_nv34_rop *rop, unsigned long bpp,
                        unsigned long code)
{
    memset(rop, 0, sizeof(*rop));
    rop->limit_bytes = PUSH_AT;
    rop->offset = 0x00800000ul;
    rop->pitch_bytes = 1024ul;
    rop->bytes_per_pixel = bpp;
    rop->rop = code;
    rop->left = 16ul;
    rop->top = 3ul;
    rop->width = 40ul;
    rop->height = 9ul;
}

/*
 * Fills that read no pattern, and solid brushes: no pattern words. DSTINVERT
 * goes as it is; a solid PATINVERT becomes SRCINVERT with the brush as the
 * rectangle colour, the pixel alone. ROP CCh is restored last.
 */
static void test_rop_fill_solid(void)
{
    struct v9x_nv34_rop rop;
    struct v9x_nv34_op op;

    rop_request(&rop, 2ul, 0x55ul);
    CHECK(v9x_nv34_build_rop(&rop, &op) == V9X_STATUS_OK);
    CHECK(op.count == 16ul);
    CHECK(op.words[0] == 0x00100300ul && op.words[1] == 4ul);
    CHECK(op.words[5] == 0x00042300ul && op.words[6] == 0x55ul);
    CHECK(op.words[7] == 0x0004c300ul && op.words[8] == 1ul);
    CHECK(op.words[11] == 0x0008c400ul);
    CHECK(op.words[12] == 0x00100003ul && op.words[13] == 0x00280009ul);
    CHECK(op.words[14] == 0x00042300ul && op.words[15] == 0xccul);

    rop_request(&rop, 2ul, 0x5aul);
    rop.pattern_kind = V9X_NV34_PATTERN_SOLID;
    rop.pattern_one = 0x1234abcdul;
    CHECK(v9x_nv34_build_rop(&rop, &op) == V9X_STATUS_OK);
    CHECK(op.count == 16ul);
    CHECK(op.words[6] == 0x66ul);
    CHECK(op.words[10] == 0xabcdul);

    /* PATCOPY to SRCCOPY; at 32 bpp the colour's top byte goes. */
    rop_request(&rop, 4ul, 0xf0ul);
    rop.pattern_kind = V9X_NV34_PATTERN_SOLID;
    rop.pattern_one = 0xff102030ul;
    CHECK(v9x_nv34_build_rop(&rop, &op) == V9X_STATUS_OK);
    CHECK(op.words[1] == 6ul && op.words[6] == 0xccul);
    CHECK(op.words[8] == 3ul && op.words[10] == 0x00102030ul);

    /* Every ROP that reads the pattern rewrites to one that reads the
     * source and not the pattern, and keeps the destination's role. */
    {
        unsigned long code;

        for (code = 0ul; code < 0x100ul; ++code) {
            if (((code >> 2) ^ code) & 0x33ul) {
                continue;   /* reads the source: not a fill */
            }
            rop_request(&rop, 1ul, code);
            rop.pattern_kind = V9X_NV34_PATTERN_SOLID;
            CHECK(v9x_nv34_build_rop(&rop, &op) == V9X_STATUS_OK);
            if ((((code >> 4) ^ code) & 0x0ful) != 0ul) {
                unsigned long out = op.words[6];
                unsigned long index;

                CHECK((((out >> 4) ^ out) & 0x0ful) == 0ul);
                for (index = 0ul; index < 8ul; ++index) {
                    unsigned long s = (index >> 1) & 1ul;
                    unsigned long d = index & 1ul;

                    CHECK(((out >> index) & 1ul) ==
                          ((code >> ((s << 2) | d)) & 1ul));
                }
            } else {
                CHECK(op.words[6] == code);
            }
        }
    }
}

/* Colour and mono patterns, at each depth's method and packing. */
static void test_rop_patterns(void)
{
    static unsigned char bits[256];
    static unsigned char mono[32];
    struct v9x_nv34_rop rop;
    struct v9x_nv34_op op;
    unsigned long i;

    for (i = 0ul; i < sizeof(bits); ++i) {
        bits[i] = (unsigned char)i;
    }
    memset(mono, 0, sizeof(mono));
    mono[0] = 0x80u;        /* row 0: leftmost pixel */
    mono[4] = 0x01u;        /* row 1: rightmost pixel */
    mono[28] = 0xa5u;       /* row 7 */

    /* 32 bpp colour, halftone brush: TYPE 2, 64 X8R8G8B8 cells, top byte
     * dropped, then the rectangle. */
    rop_request(&rop, 4ul, 0x5aul);
    rop.pattern_kind = V9X_NV34_PATTERN_COLOR;
    rop.pattern = bits;
    CHECK(v9x_nv34_build_rop(&rop, &op) == V9X_STATUS_OK);
    CHECK(op.count == 83ul);
    CHECK(op.words[5] == 0x0004430cul && op.words[6] == 2ul);
    CHECK(op.words[7] == 0x01004700ul);
    CHECK(op.words[8] == 0x00020100ul);
    CHECK(op.words[71] == 0x00fefdfcul);
    CHECK(op.words[72] == 0x00042300ul && op.words[73] == 0x5aul);
    CHECK(op.words[81] == 0x00042300ul && op.words[82] == 0xccul);

    /* 16 bpp colour: 32 R5G6B5 words, as packed. */
    rop_request(&rop, 2ul, 0xf0ul);
    rop.pattern_kind = V9X_NV34_PATTERN_COLOR;
    rop.pattern = bits;
    CHECK(v9x_nv34_build_rop(&rop, &op) == V9X_STATUS_OK);
    CHECK(op.count == 51ul);
    CHECK(op.words[7] == 0x00804500ul && op.words[8] == 0x03020100ul);
    CHECK(op.words[39] == 0x7f7e7d7cul);

    /* 8 bpp mono: 16 Y8 words, bit 7 leftmost, 0 bits zero colour. */
    rop_request(&rop, 1ul, 0xf0ul);
    rop.pattern_kind = V9X_NV34_PATTERN_MONO;
    rop.pattern = mono;
    rop.pattern_zero = 0x11111111ul;
    rop.pattern_one = 0x22222222ul;
    CHECK(v9x_nv34_build_rop(&rop, &op) == V9X_STATUS_OK);
    CHECK(op.count == 35ul);
    CHECK(op.words[7] == 0x00404400ul);
    CHECK(op.words[8] == 0x11111122ul && op.words[9] == 0x11111111ul);
    CHECK(op.words[10] == 0x11111111ul && op.words[11] == 0x22111111ul);
    /* Row 7, A5h: 1 0 1 0 0 1 0 1. */
    CHECK(op.words[22] == 0x11221122ul && op.words[23] == 0x22112211ul);

    /* 16 bpp mono. */
    rop_request(&rop, 2ul, 0x5aul);
    rop.pattern_kind = V9X_NV34_PATTERN_MONO;
    rop.pattern = mono;
    rop.pattern_zero = 0x00001111ul;
    rop.pattern_one = 0x00002222ul;
    CHECK(v9x_nv34_build_rop(&rop, &op) == V9X_STATUS_OK);
    CHECK(op.words[8] == 0x11112222ul && op.words[12] == 0x11111111ul);
    CHECK(op.words[15] == 0x22221111ul);

    /* A ROP that reads the pattern needs one. */
    rop_request(&rop, 2ul, 0x5aul);
    CHECK(v9x_nv34_build_rop(&rop, &op) == V9X_STATUS_UNSUPPORTED);
    rop.pattern_kind = V9X_NV34_PATTERN_MONO;
    CHECK(v9x_nv34_build_rop(&rop, &op) == V9X_STATUS_UNSUPPORTED);
}

/* Copies with a ROP: through the blit object, source checked. */
static void test_rop_copy(void)
{
    struct v9x_nv34_rop rop;
    struct v9x_nv34_op op;

    rop_request(&rop, 4ul, 0x66ul);
    rop.copy = 1ul;
    rop.source_left = 100ul;
    rop.source_top = 50ul;
    CHECK(v9x_nv34_build_rop(&rop, &op) == V9X_STATUS_OK);
    CHECK(op.count == 13ul);
    CHECK(op.words[1] == 6ul && op.words[6] == 0x66ul);
    CHECK(op.words[7] == 0x000ca300ul && op.words[8] == 0x00320064ul);
    CHECK(op.words[9] == 0x00030010ul && op.words[10] == 0x00090028ul);
    CHECK(op.words[12] == 0xccul);

    /* A solid brush on a copy goes as a pattern: MERGECOPY. */
    rop.rop = 0xc0ul;
    rop.pattern_kind = V9X_NV34_PATTERN_SOLID;
    rop.pattern_one = 0x00abcdeful;
    CHECK(v9x_nv34_build_rop(&rop, &op) == V9X_STATUS_OK);
    CHECK(op.count == 80ul);
    CHECK(op.words[8] == 0x00abcdeful && op.words[71] == 0x00abcdeful);

    /* A copy whose ROP reads no source, a fill that reads one, and a
     * source past the limit: refused. */
    rop.rop = 0x55ul;
    CHECK(v9x_nv34_build_rop(&rop, &op) == V9X_STATUS_UNSUPPORTED);
    rop.rop = 0x66ul;
    rop.copy = 0ul;
    CHECK(v9x_nv34_build_rop(&rop, &op) == V9X_STATUS_UNSUPPORTED);
    rop.copy = 1ul;
    rop.source_top = 0x7ff0ul;
    CHECK(v9x_nv34_build_rop(&rop, &op) == V9X_STATUS_UNSUPPORTED);
}

/* Text: the GDI rectangle's expansion, opaque and transparent, clipped. */
static void test_expand(void)
{
    struct v9x_nv34_expand expand;
    struct v9x_nv34_op op;

    memset(&expand, 0, sizeof(expand));
    expand.limit_bytes = PUSH_AT;
    expand.offset = 0ul;
    expand.pitch_bytes = 3200ul;  /* 800 x 4 */
    expand.bytes_per_pixel = 4ul;
    expand.left = 100ul;
    expand.top = 20ul;
    expand.row_dwords = 3ul;      /* 96 pixels */
    expand.height = 16ul;
    expand.clip_left = 104ul;
    expand.clip_top = 20ul;
    expand.clip_right = 190ul;
    expand.clip_bottom = 36ul;
    expand.foreground = 0xff112233ul;
    expand.background = 0x00445566ul;
    CHECK(v9x_nv34_build_expand(&expand, &op) == V9X_STATUS_OK);
    CHECK(op.count == 17ul);
    CHECK(op.words[0] == 0x00100300ul && op.words[1] == 6ul);
    CHECK(op.words[2] == (3200ul | (3200ul << 16)));
    CHECK(op.words[5] == 0x0004c300ul && op.words[6] == 3ul);
    CHECK(op.words[7] == 0x0004c304ul && op.words[8] == 1ul);
    CHECK(op.words[9] == 0x001ccbe4ul);
    CHECK(op.words[10] == 0x00140068ul && op.words[11] == 0x002400beul);
    CHECK(op.words[12] == 0x00445566ul && op.words[13] == 0x00112233ul);
    CHECK(op.words[14] == 0x00100060ul && op.words[15] == 0x00100060ul);
    CHECK(op.words[16] == 0x00140064ul);
    CHECK(v9x_nv34_expand_data(0ul, 48ul) == 0x00c0cc00ul);

    expand.transparent = 1ul;
    expand.bytes_per_pixel = 2ul;
    expand.pitch_bytes = 1600ul;
    CHECK(v9x_nv34_build_expand(&expand, &op) == V9X_STATUS_OK);
    CHECK(op.count == 15ul);
    CHECK(op.words[1] == 4ul && op.words[6] == 1ul);
    CHECK(op.words[9] == 0x0014c7ecul && op.words[12] == 0x00002233ul);
    CHECK(op.words[14] == 0x00140064ul);
    CHECK(v9x_nv34_expand_data(1ul, 128ul) == 0x0200c800ul);

    /* A string starting left of the surface: the point carries -3 as a
     * 16-bit two's complement, the clip starts at 0. */
    expand.left = -3l;
    expand.clip_left = 0ul;
    expand.clip_right = 93ul;
    CHECK(v9x_nv34_build_expand(&expand, &op) == V9X_STATUS_OK);
    CHECK(op.words[10] == 0x00140000ul && op.words[14] == 0x0014fffdul);
    expand.clip_right = 94ul;     /* past left + 96 */
    CHECK(v9x_nv34_build_expand(&expand, &op) == V9X_STATUS_UNSUPPORTED);
    expand.left = 100l;
    expand.clip_left = 104ul;
    expand.clip_right = 190ul;

    /* A clip outside the bitmap, an empty clip, a clip past the pitch. */
    expand.clip_right = 197ul;
    CHECK(v9x_nv34_build_expand(&expand, &op) == V9X_STATUS_UNSUPPORTED);
    expand.clip_right = 104ul;
    CHECK(v9x_nv34_build_expand(&expand, &op) == V9X_STATUS_UNSUPPORTED);
    expand.left = 790ul;
    expand.clip_left = 790ul;
    expand.clip_right = 801ul;
    CHECK(v9x_nv34_build_expand(&expand, &op) == V9X_STATUS_UNSUPPORTED);
}

unsigned int v9x_run_nv34_2d_tests(void)
{
    failures = 0u;
    test_setup();
    test_setup_refusals();
    test_fill();
    test_fill_refusals();
    test_copy();
    test_rop_fill_solid();
    test_rop_patterns();
    test_rop_copy();
    test_expand();
    return failures;
}
