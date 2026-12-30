#include <stdio.h>

#include "velocity9x/gf108_chan.h"
#include "velocity9x/gf108_fb.h"

/*
 * The GF108 channel builder (src\chipsets\nvidia\gf108\gf108_chan.c), word
 * by word against the encodings include\velocity9x\gf108_chan.h cites, at
 * the base the Phase 3 probe uses (video memory 96 MiB). The expected words
 * are worked out by hand from nouveau's shifts, not taken from the builder.
 */

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

#define BASE 0x06000000ul
#define CHANNEL 1ul

static v9x_u32 region[V9X_GF108_STRUCT_WORDS + 1ul];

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
    region[V9X_GF108_STRUCT_WORDS] = 0x5a5a5a5aul;
    CHECK(v9x_gf108_chan_build(BASE, CHANNEL, region,
                               V9X_GF108_STRUCT_WORDS) == V9X_STATUS_OK);
    CHECK(region[V9X_GF108_STRUCT_WORDS] == 0x5a5a5a5aul);
    /* Channel 1's page of the span the host watches. */
    CHECK(word_at(0x008ul) == 0x06081000ul);
    CHECK(word_at(0x00cul) == 0ul);
    CHECK(word_at(0x010ul) == 0x0000faceul);
    CHECK(word_at(0x030ul) == 0xfffff902ul);
    CHECK(word_at(0x048ul) == 0x06004000ul);
    CHECK(word_at(0x04cul) == 0x00090000ul);
    CHECK(word_at(0x054ul) == 0x00000002ul);
    CHECK(word_at(0x084ul) == 0x20400000ul);
    CHECK(word_at(0x094ul) == 0x30000ffful);
    CHECK(word_at(0x09cul) == 0x00000100ul);
    CHECK(word_at(0x0a4ul) == 0x1f1f1f1ful);
    CHECK(word_at(0x0a8ul) == 0x1f1f1f1ful);
    CHECK(word_at(0x0acul) == 0x0000001ful);
    CHECK(word_at(0x0b8ul) == 0xf8000000ul);
    CHECK(word_at(0x0f8ul) == 0x10003080ul);
    CHECK(word_at(0x0fcul) == 0x10000010ul);
    CHECK(word_at(0x200ul) == 0x06001000ul);
    CHECK(word_at(0x204ul) == 0ul);
    CHECK(word_at(0x208ul) == 0xfffffffful);
    CHECK(word_at(0x20cul) == 0x00000007ul);
    CHECK(word_at(0x230ul) == 0x06003004ul);
    CHECK(word_at(0x234ul) == 0ul);
    CHECK(used_words(0ul, 0x1000ul) == 19ul);
}

static void test_directory(void)
{
    static v9x_u32 entries[2ul * 1024ul + 1ul];
    v9x_u32 at;

    /* 96 MiB is in the second 64 MiB; its small page table is named in the
     * entry's high word. */
    CHECK(word_at(0x1008ul) == 0ul);
    CHECK(word_at(0x100cul) == 0x00060201ul);
    CHECK(used_words(0x1000ul, 0x1000ul) == 1ul);
    CHECK(word_at(0x2000ul) == 1ul);
    CHECK(word_at(0x2004ul) == 4ul);
    CHECK(used_words(0x2000ul, 0x4000ul) == 2ul);

    /* Through a variable, or the compiler folds the checks away. */
    at = BASE;
    CHECK(V9X_GF108_PTE_OFFSET(at) == 0x10000ul);
    CHECK(V9X_GF108_PTE_OFFSET(at + 0x1000ul) == 0x10008ul);
    CHECK(V9X_GF108_PTE_OFFSET(at + 0x01fffffful) == 0x1fff8ul);
    entries[2048] = 0x5a5a5a5aul;
    v9x_gf108_pages(BASE, 1024ul, entries);
    CHECK(entries[0] == 0x00060001ul && entries[1] == 0ul);
    CHECK(entries[2] == 0x00060011ul && entries[3] == 0ul);
    CHECK(entries[2046] == 0x00063ff1ul && entries[2047] == 0ul);
    CHECK(entries[2048] == 0x5a5a5a5aul);
}

/* BAR1's table: 128 MiB in two page tables. */
static void test_bar(void)
{
    static v9x_u32 bar[V9X_GF108_BAR_WORDS + 1ul];
    v9x_u32 index;
    v9x_u32 used = 0ul;

    bar[V9X_GF108_BAR_WORDS] = 0x5a5a5a5aul;
    CHECK(v9x_gf108_bar_build(0x06100000ul, 0x08000000ul, bar,
                              V9X_GF108_BAR_WORDS) == V9X_STATUS_OK);
    CHECK(bar[V9X_GF108_BAR_WORDS] == 0x5a5a5a5aul);
    CHECK(bar[0x200ul / 4ul] == 0x06101000ul);
    CHECK(bar[0x208ul / 4ul] == 0x07fffffful && bar[0x20cul / 4ul] == 0ul);
    CHECK(bar[0x1004ul / 4ul] == 0x00061021ul);
    CHECK(bar[0x100cul / 4ul] == 0x00061221ul);
    for (index = 0ul; index < V9X_GF108_BAR_WORDS; ++index) {
        used += bar[index] != 0ul ? 1ul : 0ul;
    }
    CHECK(used == 4ul);
    CHECK(v9x_gf108_bar_build(0x06100000ul, 0x08001000ul, bar,
                              V9X_GF108_BAR_WORDS) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_gf108_bar_build(0x06100000ul, 0x08000000ul, bar,
                              V9X_GF108_BAR_WORDS - 1ul) ==
          V9X_STATUS_INSUFFICIENT_MEMORY);
}

/* The driver's split of its 64 MiB (gf108_fb.c), and its page table: the
 * region's own page maps to itself in the first 64 MiB. */
static void test_driver_layout(void)
{
    v9x_u32 entry[2];
    v9x_u32 region_start = V9X_GF108_REGION_START;

    CHECK(v9x_gf108_region_start(0x04000000ul, 0x00300000ul) ==
          0x03e00000ul);
    CHECK(v9x_gf108_region_start(0x04000000ul, 0x03e00000ul) ==
          0x03e00000ul);
    CHECK(v9x_gf108_region_start(0x04000000ul, 0x03e00001ul) == 0ul);
    CHECK(v9x_gf108_region_start(0x03fffffful, 0x00300000ul) == 0ul);
    CHECK(v9x_gf108_surface_fits(0ul, 0x03e00000ul) != 0u);
    CHECK(v9x_gf108_surface_fits(0x03dfffffu, 1ul) != 0u);
    CHECK(v9x_gf108_surface_fits(0x03dfffffu, 2ul) == 0u);
    CHECK(v9x_gf108_surface_fits(0x03e00000ul, 1ul) == 0u);
    CHECK(v9x_gf108_surface_fits(0ul, 0ul) == 0u);
    CHECK(v9x_gf108_surface_fits(4ul, 0xfffffffful) == 0u);

    CHECK(v9x_gf108_chan_build(region_start, CHANNEL, region,
                               V9X_GF108_STRUCT_WORDS) == V9X_STATUS_OK);
    CHECK(word_at(0x1000ul) == 0ul && word_at(0x1004ul) == 0x0003e201ul);
    CHECK(word_at(0x008ul) == 0x03e81000ul);
    CHECK(word_at(0x200ul) == 0x03e01000ul);
    v9x_gf108_pages(region_start, 1ul, entry);
    CHECK(entry[0] == 0x0003e001ul && entry[1] == 0ul);
    CHECK(V9X_GF108_PTE_OFFSET(region_start) == 0x1f000ul);
}

static void test_refusals(void)
{
    CHECK(v9x_gf108_chan_build(BASE + 0x100ul, CHANNEL, region,
                               V9X_GF108_STRUCT_WORDS) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_gf108_chan_build(BASE, 128ul, region,
                               V9X_GF108_STRUCT_WORDS) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_gf108_chan_build(BASE, CHANNEL, region,
                               V9X_GF108_STRUCT_WORDS - 1ul) ==
          V9X_STATUS_INSUFFICIENT_MEMORY);
}

static void test_words(void)
{
    v9x_u32 push[V9X_GF108_PUSH_MAX_WORDS];
    v9x_u32 entry[2];
    struct v9x_gf108_blt blt;

    v9x_gf108_gp_entry(0x06010080ul, 18ul, entry);
    CHECK(entry[0] == 0x06010080ul && entry[1] == 0x00004800ul);

    CHECK(v9x_gf108_push_host_release(push, 0x06007000ul, 7ul) == 5ul);
    CHECK(push[0] == 0x20040004ul);
    CHECK(push[1] == 0ul && push[2] == 0x06007000ul && push[3] == 7ul);
    CHECK(push[4] == 0x01100002ul);

    CHECK(v9x_gf108_push_bind(push) == 2ul);
    CHECK(push[0] == 0x20018000ul && push[1] == 0x000490b5ul);

    blt.source = 0x06200000ul;
    blt.source_pitch = 512ul;
    blt.dest = 0x06210010ul;
    blt.dest_pitch = 1024ul;
    blt.width = 40ul;
    blt.height = 30ul;
    blt.bytes_per_pixel = 4ul;
    blt.colour = 0x11223344ul;
    CHECK(v9x_gf108_push_copy(push, &blt, 0x06007000ul, 9ul) == 15ul);
    CHECK(push[0] == 0x200880c3ul);
    CHECK(push[1] == 0ul && push[2] == 0x06200000ul);
    CHECK(push[3] == 0ul && push[4] == 0x06210010ul);
    CHECK(push[5] == 512ul && push[6] == 1024ul);
    CHECK(push[7] == 160ul && push[8] == 30ul);
    CHECK(push[9] == 0x200380ceul && push[10] == 0ul);
    CHECK(push[11] == 0x06007000ul && push[12] == 9ul);
    CHECK(push[13] == 0x200180c0ul && push[14] == 0x00003110ul);
    CHECK(v9x_gf108_push_copy(push, &blt, 0ul, 0ul) == 11ul);
    CHECK(push[10] == 0x00000110ul);

    /* A fill counts pixels and names their size in FORMAT. */
    CHECK(v9x_gf108_push_fill(push, &blt, 0x06007000ul, 9ul) == 18ul);
    CHECK(push[0] == 0x200280cbul);
    CHECK(push[1] == 0x00030004ul && push[2] == 0x11223344ul);
    CHECK(push[5] == 0x06210010ul && push[7] == 0x06210010ul);
    CHECK(push[8] == 1024ul && push[9] == 1024ul && push[10] == 40ul);
    CHECK(push[17] == 0x00003111ul);
    blt.bytes_per_pixel = 2ul;
    CHECK(v9x_gf108_push_fill(push, &blt, 0ul, 0ul) == 14ul);
    CHECK(push[1] == 0x00010004ul);
    blt.bytes_per_pixel = 1ul;
    CHECK(v9x_gf108_push_fill(push, &blt, 0ul, 0ul) == 14ul);
    CHECK(push[1] == 0x00000004ul);

    /* What the microcode would refuse is refused here. */
    blt.bytes_per_pixel = 3ul;
    CHECK(v9x_gf108_push_fill(push, &blt, 0ul, 0ul) == 0ul);
    blt.bytes_per_pixel = 4ul;
    blt.width = 0x4000ul;
    CHECK(v9x_gf108_push_copy(push, &blt, 0ul, 0ul) == 0ul);
    blt.width = 16ul;
    blt.height = 0x2000ul;
    CHECK(v9x_gf108_push_copy(push, &blt, 0ul, 0ul) == 0ul);
    blt.height = 16ul;
    blt.dest_pitch = 0x80000ul;
    CHECK(v9x_gf108_push_fill(push, &blt, 0ul, 0ul) == 0ul);
    blt.dest_pitch = 512ul;
    blt.dest = blt.source + 512ul * 15ul + 60ul;
    CHECK(v9x_ga102_blt_overlaps(&blt) != V9X_FALSE);
    CHECK(v9x_gf108_push_copy(push, &blt, 0ul, 0ul) == 0ul);
    blt.dest += 4ul;
    CHECK(v9x_ga102_blt_overlaps(&blt) == V9X_FALSE);
}

/* The microcode starts with a cleared stack pointer and its interrupt
 * handler's address; its data ends with the end mark of its method table. */
static void test_microcode(void)
{
    v9x_u32 index;
    v9x_u32 sum = 0ul;

    for (index = 0ul; index < V9X_GF108_CE_CODE_WORDS; ++index) {
        sum = (sum << 1 | sum >> 31) ^ v9x_gf108_ce_code[index];
    }
    for (index = 0ul; index < V9X_GF108_CE_DATA_WORDS; ++index) {
        sum = (sum << 1 | sum >> 31) ^ v9x_gf108_ce_data[index];
    }
    CHECK(v9x_gf108_ce_data[V9X_GF108_CE_DATA_WORDS - 1ul] == 0x00000800ul);
    CHECK(v9x_gf108_ce_data[64] == 0x00010000ul);
    CHECK(sum != 0ul);
}

unsigned int v9x_run_gf108_chan_tests(void)
{
    test_instance();
    test_directory();
    test_bar();
    test_words();
    test_driver_layout();
    test_refusals();
    test_microcode();
    return failures;
}
