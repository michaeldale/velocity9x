#include <stdio.h>
#include <string.h>

#include "velocity9x/ga102_chan.h"

/*
 * The GA102 channel builder (src\chipsets\nvidia\ga102\ga102_chan.c), word
 * by word against the encodings include\velocity9x\ga102_chan.h cites, at
 * the base the Phase 3 probe uses (video memory 128 MiB).
 */

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

#define BASE 0x08000000ul
#define CHANNEL 1ul
#define VECTOR 0xc0000007ul

static v9x_u32 region[V9X_GA102_STRUCT_WORDS + 1ul];

static v9x_u32 word_at(v9x_u32 byte_offset)
{
    return region[byte_offset / 4ul];
}

static v9x_u32 used_words(v9x_u32 from, v9x_u32 bytes)
{
    v9x_u32 at;
    v9x_u32 used = 0ul;

    for (at = from; at < from + bytes; at += 4ul) {
        if (word_at(at) != 0ul) {
            ++used;
        }
    }
    return used;
}

static void test_instance(void)
{
    v9x_u32 index;

    region[V9X_GA102_STRUCT_WORDS] = 0x5a5a5a5aul;
    CHECK(v9x_ga102_chan_build(BASE, CHANNEL, VECTOR, region,
                               V9X_GA102_STRUCT_WORDS) == V9X_STATUS_OK);
    CHECK(region[V9X_GA102_STRUCT_WORDS] == 0x5a5a5a5aul);
    CHECK(word_at(0x010ul) == 0x0000faceul);
    CHECK(word_at(0x030ul) == 0x7ffff902ul);
    CHECK(word_at(0x048ul) == 0x08007000ul);
    CHECK(word_at(0x04cul) == 0x00090000ul);
    CHECK(word_at(0x084ul) == 0x20400000ul);
    CHECK(word_at(0x094ul) == 0x30000ffful);
    CHECK(word_at(0x0acul) == 0x00020000ul);
    CHECK(word_at(0x0e4ul) == 0ul);
    CHECK(word_at(0x0e8ul) == 1ul);
    CHECK(word_at(0x0f4ul) == 0x00001000ul);
    CHECK(word_at(0x0f8ul) == 0x80000007ul);
    CHECK(word_at(0x220ul) == 0x08008000ul);
    CHECK(word_at(0x224ul) == 0ul);
    /* The page directory pointer, and Volta's copy of it. */
    CHECK(word_at(0x200ul) == 0x08001c00ul);
    CHECK(word_at(0x204ul) == 0ul);
    CHECK(word_at(0x208ul) == 0xfffffffful);
    CHECK(word_at(0x20cul) == 0x0001fffful);
    CHECK(word_at(0x21cul) == 0ul);
    CHECK(word_at(0x298ul) == 1ul);
    CHECK(word_at(0x29cul) == 0ul);
    CHECK(word_at(0x2a0ul) == 0x08001c00ul);
    CHECK(word_at(0x2a4ul) == 0ul);
    for (index = 1ul; index < 64ul; ++index) {
        CHECK(word_at(0x2a0ul + index * 16ul) == 1ul);
        CHECK(word_at(0x2a4ul + index * 16ul) == 1ul);
        CHECK(word_at(0x2a8ul + index * 16ul) == 0ul);
    }
}

static void test_directory(void)
{
    /* Each level points at the next; only the window's two pages map. */
    CHECK(word_at(0x1000ul) == 0x00800202ul);
    CHECK(word_at(0x2000ul) == 0x00800302ul);
    CHECK(word_at(0x3000ul) == 0x00800402ul);
    CHECK(word_at(0x4000ul + 64ul * 16ul) == 0x00800001ul);
    CHECK(word_at(0x4000ul + 65ul * 16ul) == 0x00820001ul);
    CHECK(used_words(0x1000ul, 0x3000ul) == 3ul);
    CHECK(used_words(0x4000ul, 0x1000ul) == 2ul);
}

static void test_runlist(void)
{
    CHECK(word_at(0x5000ul) == 0x80030001ul);
    CHECK(word_at(0x5004ul) == 1ul);
    CHECK(word_at(0x5008ul) == 1ul);
    CHECK(word_at(0x500cul) == 0ul);
    CHECK(word_at(0x5010ul) == 0x08006000ul);
    CHECK(word_at(0x5014ul) == 0ul);
    CHECK(word_at(0x5018ul) == 0x08000001ul);
    CHECK(word_at(0x501cul) == 0ul);
    /* USERD, the ring, the fault buffer and the semaphores start at 0. */
    CHECK(used_words(0x6000ul, 0x4000ul) == 0ul);
}

static void test_refusals(void)
{
    CHECK(v9x_ga102_chan_build(BASE + 0x1000ul, 1ul, 0ul, region,
                               V9X_GA102_STRUCT_WORDS) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ga102_chan_build(BASE, 0ul, 0ul, region,
                               V9X_GA102_STRUCT_WORDS) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ga102_chan_build(BASE, 2048ul, 0ul, region,
                               V9X_GA102_STRUCT_WORDS) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ga102_chan_build(BASE, 1ul, 0ul, 0,
                               V9X_GA102_STRUCT_WORDS) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ga102_chan_build(BASE, 1ul, 0ul, region,
                               V9X_GA102_STRUCT_WORDS - 1ul) ==
          V9X_STATUS_INSUFFICIENT_MEMORY);
    /* Two pages either side of a 512 MiB line, and past 4 GiB. */
    CHECK(v9x_ga102_chan_build(0x1fe00000ul, 1ul, 0ul, region,
                               V9X_GA102_STRUCT_WORDS) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ga102_chan_build(0xffe00000ul, 1ul, 0ul, region,
                               V9X_GA102_STRUCT_WORDS) ==
          V9X_STATUS_INTEGER_OVERFLOW);
}

static void test_host_words(void)
{
    static const v9x_u32 release[6] = {
        0x20050017ul, 0x08009000ul, 0ul, 0xfeed0001ul, 0ul, 0x00100001ul
    };
    v9x_u32 push[V9X_GA102_PUSH_MAX_WORDS];
    v9x_u32 entry[2];

    CHECK(v9x_ga102_push_host_release(push, 0x08009000ul, 0xfeed0001ul) ==
          6ul);
    CHECK(memcmp(push, release, sizeof(release)) == 0);
    CHECK(v9x_ga102_push_bind(push) == 2ul);
    CHECK(push[0] == 0x20018000ul);
    CHECK(push[1] == 0x0000c7b5ul);
    v9x_ga102_gp_entry(0x08010040ul, 6ul, entry);
    CHECK(entry[0] == 0x08010040ul);
    CHECK(entry[1] == 0x00001800ul);
}

static void set_blt(struct v9x_ga102_blt *blt, v9x_u32 bytes_per_pixel)
{
    blt->source = 0x08200000ul;
    blt->source_pitch = 512ul;
    blt->dest = 0x08220010ul;
    blt->dest_pitch = 1024ul;
    blt->width = 33ul;
    blt->height = 7ul;
    blt->bytes_per_pixel = bytes_per_pixel;
    blt->colour = 0x00a5c3e1ul;
}

static void test_copy_words(void)
{
    static const v9x_u32 copy[15] = {
        0x20088100ul, 0ul, 0x08200000ul, 0ul, 0x08220010ul, 512ul, 1024ul,
        132ul, 7ul,
        0x20038090ul, 0ul, 0x08009000ul, 5ul,
        0x200180c0ul, 0x0000038eul
    };
    struct v9x_ga102_blt blt;
    v9x_u32 push[V9X_GA102_PUSH_MAX_WORDS];

    set_blt(&blt, 4ul);
    CHECK(v9x_ga102_push_copy(push, &blt, 0x08009000ul, 5ul) == 15ul);
    CHECK(memcmp(push, copy, sizeof(copy)) == 0);
    /* No semaphore: four words fewer, and the launch says so. */
    CHECK(v9x_ga102_push_copy(push, &blt, 0ul, 0ul) == 11ul);
    CHECK(push[9] == 0x200180c0ul);
    CHECK(push[10] == 0x00000386ul);
    set_blt(&blt, 1ul);
    CHECK(v9x_ga102_push_copy(push, &blt, 0ul, 0ul) == 11ul);
    CHECK(push[7] == 33ul);
}

static void test_fill_words(void)
{
    struct v9x_ga102_blt blt;
    v9x_u32 push[V9X_GA102_PUSH_MAX_WORDS];

    set_blt(&blt, 4ul);
    CHECK(v9x_ga102_push_fill(push, &blt, 0x08009000ul, 9ul) == 19ul);
    CHECK(push[0] == 0x200181c0ul);
    CHECK(push[1] == 0x00a5c3e1ul);
    CHECK(push[2] == 0x200181c2ul);
    CHECK(push[3] == 0x00030004ul);
    /* The source is the destination; the length is in pixels. */
    CHECK(push[6] == 0x08220010ul);
    CHECK(push[8] == 0x08220010ul);
    CHECK(push[9] == 1024ul);
    CHECK(push[11] == 33ul);
    CHECK(push[12] == 7ul);
    CHECK(push[18] == 0x0000078eul);
    set_blt(&blt, 2ul);
    CHECK(v9x_ga102_push_fill(push, &blt, 0ul, 0ul) == 15ul);
    CHECK(push[3] == 0x00010004ul);
    set_blt(&blt, 1ul);
    CHECK(v9x_ga102_push_fill(push, &blt, 0ul, 0ul) == 15ul);
    CHECK(push[3] == 0x00000004ul);
    CHECK(push[14] == 0x00000786ul);
}

static void test_blt_refusals(void)
{
    struct v9x_ga102_blt blt;
    v9x_u32 push[V9X_GA102_PUSH_MAX_WORDS];

    set_blt(&blt, 3ul);
    CHECK(v9x_ga102_push_fill(push, &blt, 0ul, 0ul) == 0ul);
    CHECK(v9x_ga102_push_copy(push, &blt, 0ul, 0ul) == 0ul);
    set_blt(&blt, 4ul);
    blt.width = 0ul;
    CHECK(v9x_ga102_push_fill(push, &blt, 0ul, 0ul) == 0ul);
    set_blt(&blt, 4ul);
    blt.height = 0ul;
    CHECK(v9x_ga102_push_copy(push, &blt, 0ul, 0ul) == 0ul);

    /* Overlap: one byte short of the source's end, then clear of it. */
    set_blt(&blt, 4ul);
    blt.dest_pitch = 512ul;
    blt.dest = blt.source + 6ul * 512ul + 132ul - 1ul;
    CHECK(v9x_ga102_blt_overlaps(&blt) == V9X_TRUE);
    CHECK(v9x_ga102_push_copy(push, &blt, 0ul, 0ul) == 0ul);
    ++blt.dest;
    CHECK(v9x_ga102_blt_overlaps(&blt) == V9X_FALSE);
    CHECK(v9x_ga102_push_copy(push, &blt, 0ul, 0ul) == 11ul);
    /* And the destination below the source. */
    blt.dest = blt.source - (6ul * 512ul + 132ul);
    CHECK(v9x_ga102_blt_overlaps(&blt) == V9X_FALSE);
    ++blt.dest;
    CHECK(v9x_ga102_blt_overlaps(&blt) == V9X_TRUE);
}

unsigned int v9x_run_ga102_chan_tests(void)
{
    failures = 0u;
    test_instance();
    test_directory();
    test_runlist();
    test_refusals();
    test_host_words();
    test_copy_words();
    test_fill_words();
    test_blt_refusals();
    return failures;
}
