#include <stdio.h>
#include <string.h>

#include "velocity9x/ga102_chan.h"
#include "velocity9x/ga102_fb.h"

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
#define MAP 0x00400000ul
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
    CHECK(v9x_ga102_chan_build(BASE, BASE, MAP, CHANNEL, VECTOR, region,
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

/* The same memory at a second address, with a page kind. */
static void test_alias(void)
{
    static v9x_u32 copy[V9X_GA102_STRUCT_WORDS];

    memcpy(copy, region, sizeof copy);
    CHECK(v9x_ga102_chan_alias(copy, V9X_GA102_STRUCT_WORDS, BASE,
                               0x00400000ul, BASE + 0x02000000ul,
                               V9X_GA102_KIND_GENERIC) == V9X_STATUS_OK);
    CHECK(copy[(0x4000ul + 80ul * 16ul) / 4ul] == 0x00800001ul);
    CHECK(copy[(0x4000ul + 80ul * 16ul) / 4ul + 1ul] == 0x06000000ul);
    CHECK(copy[(0x4000ul + 81ul * 16ul) / 4ul] == 0x00820001ul);
    CHECK(copy[(0x4000ul + 81ul * 16ul) / 4ul + 1ul] == 0x06000000ul);
    memset(&copy[(0x4000ul + 80ul * 16ul) / 4ul], 0, 32u);
    CHECK(memcmp(copy, region, sizeof copy) == 0);

    /* Over what is mapped, into another 512 MiB, in part of a page. */
    CHECK(v9x_ga102_chan_alias(copy, V9X_GA102_STRUCT_WORDS, BASE,
                               0x00400000ul, BASE + 0x00200000ul,
                               V9X_GA102_KIND_GENERIC) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ga102_chan_alias(copy, V9X_GA102_STRUCT_WORDS, BASE,
                               0x00400000ul, 0x20000000ul,
                               V9X_GA102_KIND_GENERIC) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ga102_chan_alias(copy, V9X_GA102_STRUCT_WORDS, BASE,
                               0x00400000ul, BASE + 0x02001000ul,
                               V9X_GA102_KIND_GENERIC) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ga102_chan_alias(copy, V9X_GA102_STRUCT_WORDS - 1ul, BASE,
                               0x00400000ul, BASE + 0x02000000ul,
                               V9X_GA102_KIND_GENERIC) ==
          V9X_STATUS_INSUFFICIENT_MEMORY);
    CHECK(memcmp(copy, region, sizeof copy) == 0);
}

/* The driver's region, 14 MiB into the 16 MiB it maps (ga102_fb.h). */
/* One entry at a time, for a directory in use. */
static void test_pages(void)
{
    v9x_u32 entry[4];

    entry[0] = 0x04000000ul;
    entry[1] = 0x1fe00000ul;
    CHECK(V9X_GA102_PD0_ENTRY(entry[0]) == V9X_GA102_PD0 + 32ul * 16ul);
    CHECK(V9X_GA102_PD0_ENTRY(entry[1]) == V9X_GA102_PD0 + 255ul * 16ul);
    v9x_ga102_page_large(0x10200000ul, V9X_GA102_KIND_GENERIC, entry);
    CHECK(entry[0] == 0x01020001ul && entry[1] == 0x06000000ul &&
          entry[2] == 0ul && entry[3] == 0ul);
    v9x_ga102_page_large(0x0d000000ul, V9X_GA102_KIND_Z16, entry);
    CHECK(entry[0] == 0x00d00001ul && entry[1] == 0x01000000ul);
    /* A table in video memory, in the entry's second half. */
    v9x_ga102_page_table(0x08f80000ul, entry);
    CHECK(entry[0] == 0ul && entry[1] == 0ul && entry[2] == 0x008f8002ul &&
          entry[3] == 0ul);
    /* Valid, coherent host memory, volatile; the page's own low bits
     * (a CPU page table entry's flags) are dropped. */
    v9x_ga102_page_host(0x12345067ul, entry);
    CHECK(entry[0] == 0x0123450dul && entry[1] == 0ul);
}

static void test_driver_directory(void)
{
    v9x_u32 page;

    CHECK(v9x_ga102_chan_build(V9X_GA102_REGION_START, 0ul,
                               V9X_GA102_FB_BYTES, CHANNEL, VECTOR, region,
                               V9X_GA102_STRUCT_WORDS) == V9X_STATUS_OK);
    CHECK(word_at(0x200ul) == 0x00e01c00ul);
    CHECK(word_at(0x1000ul) == 0x000e0202ul);
    CHECK(word_at(0x3000ul) == 0x000e0402ul);
    for (page = 0ul; page < 8ul; ++page) {
        CHECK(word_at(0x4000ul + page * 16ul) == ((page << 17) | 1ul));
    }
    CHECK(used_words(0x4000ul, 0x1000ul) == 8ul);
    CHECK(word_at(0x5018ul) == 0x00e00001ul);
}

/* The heap ends at the region when the screen leaves it whole. */
static void test_region_start(void)
{
    CHECK(v9x_ga102_region_start(0x01000000ul, 0x007e9000ul) ==
          0x00e00000ul);
    CHECK(v9x_ga102_region_start(0x01000000ul, 0x00e00000ul) ==
          0x00e00000ul);
    CHECK(v9x_ga102_region_start(0x01000000ul, 0x00e00001ul) == 0ul);
    CHECK(v9x_ga102_region_start(0x00fffffful, 0x00100000ul) == 0ul);
    CHECK(v9x_ga102_region_start(0x08000000ul, 0x00100000ul) ==
          0x00e00000ul);
}

/* Surfaces lie on the screen's side of the region or in the heap, whole. */
static void test_surface_fits(void)
{
    CHECK(v9x_ga102_surface_fits(0ul, 0x007e9000ul) != 0u);
    CHECK(v9x_ga102_surface_fits(0x00dff000ul, 0x1000ul) != 0u);
    CHECK(v9x_ga102_surface_fits(0x00dff000ul, 0x1001ul) == 0u);
    /* The channel's region, and the BIOS's data at 010E0000h. */
    CHECK(v9x_ga102_surface_fits(0x00e00000ul, 4ul) == 0u);
    CHECK(v9x_ga102_surface_fits(0x010e0000ul, 4ul) == 0u);
    CHECK(v9x_ga102_surface_fits(0x011ffffful, 2ul) == 0u);
    /* A 1920x1080x32 back buffer at each end of the heap. */
    CHECK(v9x_ga102_surface_fits(0x01200000ul, 0x007e9000ul) != 0u);
    CHECK(v9x_ga102_surface_fits(0x03817000ul, 0x007e9001ul) != 0u);
    CHECK(v9x_ga102_surface_fits(0x06817000ul, 0x007e9000ul) != 0u);
    CHECK(v9x_ga102_surface_fits(0x06817000ul, 0x007e9001ul) == 0u);
    CHECK(v9x_ga102_surface_fits(0x07000000ul, 4ul) == 0u);
    CHECK(v9x_ga102_surface_fits(0x01200000ul, 0xfffffffful) == 0u);
    CHECK(v9x_ga102_surface_fits(0x01200000ul, 0ul) == 0u);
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
    CHECK(v9x_ga102_chan_build(BASE + 0x1000ul, BASE, MAP, 1ul, 0ul, region,
                               V9X_GA102_STRUCT_WORDS) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ga102_chan_build(BASE, BASE, MAP, 0ul, 0ul, region,
                               V9X_GA102_STRUCT_WORDS) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ga102_chan_build(BASE, BASE, MAP, 2048ul, 0ul, region,
                               V9X_GA102_STRUCT_WORDS) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ga102_chan_build(BASE, BASE, MAP, 1ul, 0ul, 0,
                               V9X_GA102_STRUCT_WORDS) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ga102_chan_build(BASE, BASE, MAP, 1ul, 0ul, region,
                               V9X_GA102_STRUCT_WORDS - 1ul) ==
          V9X_STATUS_INSUFFICIENT_MEMORY);
    /* The region outside the map, below and above it; no map; a map that
     * is not whole pages. */
    CHECK(v9x_ga102_chan_build(BASE, BASE + 0x200000ul, MAP, 1ul, 0ul,
                               region, V9X_GA102_STRUCT_WORDS) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ga102_chan_build(BASE, 0ul, BASE, 1ul, 0ul, region,
                               V9X_GA102_STRUCT_WORDS) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ga102_chan_build(BASE, BASE, 0ul, 1ul, 0ul, region,
                               V9X_GA102_STRUCT_WORDS) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ga102_chan_build(BASE, BASE, MAP + 0x1000ul, 1ul, 0ul, region,
                               V9X_GA102_STRUCT_WORDS) ==
          V9X_STATUS_INVALID_ARGUMENT);
    /* Two pages either side of a 512 MiB line, and past 4 GiB. */
    CHECK(v9x_ga102_chan_build(0x1fe00000ul, 0x1fe00000ul, MAP, 1ul, 0ul,
                               region,
                               V9X_GA102_STRUCT_WORDS) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ga102_chan_build(0xffe00000ul, 0xffe00000ul, MAP, 1ul, 0ul,
                               region,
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
    /* A float surface's, moved as the bytes they are. */
    set_blt(&blt, 8ul);
    CHECK(v9x_ga102_push_copy(push, &blt, 0ul, 0ul) == 11ul);
    CHECK(push[7] == 264ul);
    blt.dest_pitch = 512ul;
    blt.width = 32ul;
    blt.bytes_per_pixel = 16ul;
    CHECK(v9x_ga102_push_copy(push, &blt, 0ul, 0ul) == 11ul);
    CHECK(push[7] == 512ul);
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
    /* A fill's colour is 32 bits. */
    set_blt(&blt, 8ul);
    CHECK(v9x_ga102_push_fill(push, &blt, 0ul, 0ul) == 0ul);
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

/*
 * Bands against memmove: the engine is a plain copy of memory here, run band
 * by band through a scratch, for moves by lines, by pixels and by both, in
 * both directions.
 */
#define BAND_PITCH 64ul
#define BAND_BYTES 4096ul
static unsigned char band_now[BAND_BYTES];
static unsigned char band_right[BAND_BYTES];
static unsigned char band_scratch[1024];

static void band_move(v9x_u32 source, v9x_u32 dest, v9x_u32 scratch_bytes)
{
    static unsigned char whole[BAND_BYTES];
    struct v9x_ga102_blt blt;
    struct v9x_ga102_blt band;
    v9x_u32 pitch = 0ul;
    v9x_u32 lines = 0ul;
    v9x_u32 index;
    v9x_u32 at;
    v9x_u32 y;

    for (at = 0ul; at < BAND_BYTES; ++at) {
        band_now[at] = (unsigned char)(at * 7ul + (at >> 6));
        band_right[at] = band_now[at];
        whole[at] = band_now[at];
    }
    blt.source = source;
    blt.dest = dest;
    blt.source_pitch = BAND_PITCH;
    blt.dest_pitch = BAND_PITCH;
    blt.width = 10ul;
    blt.height = 23ul;
    blt.bytes_per_pixel = 4ul;
    blt.colour = 0ul;
    for (y = 0ul; y < blt.height; ++y) {
        memcpy(band_right + dest + y * BAND_PITCH,
               whole + source + y * BAND_PITCH, 40u);
    }
    for (index = 0ul; index < 100ul &&
         v9x_ga102_band(&blt, scratch_bytes, index, &band, &pitch) !=
             V9X_FALSE; ++index) {
        CHECK(pitch == 256ul);
        CHECK(band.height * pitch <= scratch_bytes);
        for (y = 0ul; y < band.height; ++y) {
            memcpy(band_scratch + y * pitch,
                   band_now + band.source + y * BAND_PITCH, 40u);
        }
        for (y = 0ul; y < band.height; ++y) {
            memcpy(band_now + band.dest + y * BAND_PITCH,
                   band_scratch + y * pitch, 40u);
        }
        lines += band.height;
    }
    CHECK(lines == blt.height);
    CHECK(memcmp(band_now, band_right, sizeof(band_now)) == 0);
}

static void test_bands(void)
{
    static const v9x_u32 moves[8][2] = {
        { 640ul, 576ul }, { 640ul, 704ul },     /* one line up, down */
        { 640ul, 636ul }, { 640ul, 644ul },     /* one pixel */
        { 640ul, 652ul }, { 652ul, 640ul },
        { 640ul, 1228ul }, { 1228ul, 640ul }
    };
    struct v9x_ga102_blt blt;
    struct v9x_ga102_blt band;
    v9x_u32 pitch;
    v9x_u32 index;

    for (index = 0ul; index < 8ul; ++index) {
        band_move(moves[index][0], moves[index][1], 256ul);
        band_move(moves[index][0], moves[index][1], 1000ul);
        band_move(moves[index][0], moves[index][1], 1024ul);
    }

    set_blt(&blt, 4ul);
    CHECK(v9x_ga102_band(&blt, 0x10000ul, 0ul, &band, &pitch) == V9X_FALSE);
    blt.dest_pitch = blt.source_pitch;
    CHECK(v9x_ga102_band(&blt, 0x10000ul, 0ul, &band, &pitch) == V9X_TRUE);
    CHECK(band.height == blt.height && band.source == blt.source);
    CHECK(v9x_ga102_band(&blt, 0x10000ul, 1ul, &band, &pitch) == V9X_FALSE);
    CHECK(v9x_ga102_band(&blt, 255ul, 0ul, &band, &pitch) == V9X_FALSE);
    blt.width = 129ul;
    CHECK(v9x_ga102_band(&blt, 0x10000ul, 0ul, &band, &pitch) == V9X_FALSE);
}

unsigned int v9x_run_ga102_chan_tests(void)
{
    failures = 0u;
    test_instance();
    test_directory();
    test_alias();
    test_pages();
    test_runlist();
    test_refusals();
    test_host_words();
    test_copy_words();
    test_fill_words();
    test_blt_refusals();
    test_bands();
    test_driver_directory();
    test_region_start();
    test_surface_fits();
    return failures;
}
