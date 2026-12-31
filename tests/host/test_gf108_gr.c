#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "velocity9x/gf108_gr.h"

/*
 * The GF108 graphics start-up (src\chipsets\nvidia\gf108\gf108_gr.c) and its
 * 2D words (gf108_2d.c).
 *
 * The start-up is held to nouveau's own: its functions, made plain C, ran
 * against the register file below on the build machine, and the number of
 * writes and the digest of every address and value, in order, are what they
 * gave (docs\decisions\2026-12-31-gf108-graphics-engine.md). Two of its
 * calls were left out there, with empty lists for units this chip has not.
 */

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

#define REGISTER_WORDS 0x200000ul

/* What the units need is what the caller is told to give. */
typedef char attribute_bytes_match[
    0x20ul * (0x324ul + 0x324ul) * V9X_GF108_TPC_MAX ==
    V9X_GF108_ATTRIBUTE_BYTES ? 1 : -1];

static v9x_u32 *registers;
static v9x_u32 falcon_data[2][0x400];
static v9x_u32 falcon_code[2][0x800];
static v9x_u32 data_at[2];
static v9x_u32 code_at[2];
static v9x_u32 writes;
static v9x_u32 digest;
static v9x_u32 never;       /* a register whose wait gives up */
static v9x_u32 lost;        /* a code word that does not arrive, + 1 */

static int falcon_of(v9x_u32 offset)
{
    if (offset >= 0x409000ul && offset < 0x409200ul) {
        return 0;
    }
    return offset >= 0x41a000ul && offset < 0x41a200ul ? 1 : -1;
}

static void reset(v9x_u32 tpcs)
{
    v9x_u32 index;

    for (index = 0ul; index < REGISTER_WORDS; ++index) {
        registers[index] = ((index * 0x9e3779b1ul) ^ 0x5bd1e995ul) &
                           0xfffffffful;
    }
    registers[0x000200ul / 4ul] = 0xe011313dul;
    registers[0x409604ul / 4ul] = 0x00020001ul;
    registers[0x502608ul / 4ul] = 0x00040000ul | tpcs;
    registers[0x022430ul / 4ul] = 1ul;
    registers[0x022434ul / 4ul] = 2ul;
    registers[0x121c74ul / 4ul] = 1ul;
    registers[0x100c80ul / 4ul] = 0x00208001ul;
    registers[0x100800ul / 4ul] = 2ul;
    memset(falcon_data, 0, sizeof(falcon_data));
    memset(falcon_code, 0, sizeof(falcon_code));
    writes = 0ul;
    digest = 0ul;
    never = 0ul;
    lost = 0ul;
}

static v9x_u32 card_read(v9x_u32 offset)
{
    int falcon = falcon_of(offset);
    v9x_u32 at;

    if (offset == 0x400700ul || offset == 0x40060cul ||
        offset == 0x404170ul || offset == 0x409b00ul) {
        return 0ul;
    }
    if (offset == 0x409800ul) {
        return 0x80000000ul;
    }
    if (offset == 0x409804ul) {
        return 0x15c00ul;
    }
    if (falcon >= 0 && (offset & 0xffful) == 0x1c4ul) {
        at = data_at[falcon];
        data_at[falcon] += 4ul;
        return falcon_data[falcon][(at & 0xffful) / 4ul];
    }
    if (falcon >= 0 && (offset & 0xffful) == 0x184ul) {
        at = code_at[falcon];
        code_at[falcon] += 4ul;
        return falcon_code[falcon][(at & 0x1ffful) / 4ul];
    }
    return registers[offset / 4ul];
}

static void card_write(v9x_u32 offset, v9x_u32 value)
{
    int falcon = falcon_of(offset);
    v9x_u32 low = offset & 0xffful;

    CHECK((offset & 3ul) == 0ul && offset < REGISTER_WORDS * 4ul);
    if (falcon >= 0 && low == 0x1c0ul) {
        data_at[falcon] = value;
    } else if (falcon >= 0 && low == 0x180ul) {
        code_at[falcon] = value;
    } else if (falcon >= 0 && low == 0x1c4ul) {
        falcon_data[falcon][(data_at[falcon] & 0xffful) / 4ul] = value;
        data_at[falcon] += 4ul;
    } else if (falcon >= 0 && low == 0x184ul) {
        if (lost == 0ul || (code_at[falcon] & 0x1ffful) / 4ul != lost - 1ul) {
            falcon_code[falcon][(code_at[falcon] & 0x1ffful) / 4ul] = value;
        }
        code_at[falcon] += 4ul;
    }
    /* Reading the memories back is ours, not nouveau's. */
    if (falcon >= 0 && (low == 0x1c0ul || low == 0x180ul) &&
        (value & 0x02000000ul) != 0ul) {
        return;
    }
    registers[offset / 4ul] = value;
    digest = ((digest << 1) | (digest >> 31)) ^ offset;
    digest = ((digest << 1) | (digest >> 31)) ^ value;
    ++writes;
}

static v9x_u16 card_wait(v9x_u32 offset, v9x_u32 mask, v9x_u32 value)
{
    if (offset == never) {
        return V9X_FALSE;
    }
    return (v9x_u16)((card_read(offset) & mask) == value ? V9X_TRUE :
                                                           V9X_FALSE);
}

static void card_pause(void)
{
}

static const struct v9x_gf108_card card = {
    card_read, card_write, card_wait, card_pause, 0
};
static const struct v9x_gf108_gr_buffers buffers = {
    0x06508000ul, 0x06510000ul, 0x06520000ul, 0x06540000ul, 0x06560000ul
};

static void test_start(v9x_u32 tpcs, v9x_u32 start_writes,
                       v9x_u32 all_writes, v9x_u32 all_digest)
{
    struct v9x_gf108_gr gr;

    memset(&gr, 0, sizeof(gr));
    reset(tpcs);
    CHECK(v9x_gf108_gr_units(&card, &gr) == 0);
    CHECK(gr.tpcs == tpcs && gr.rops == 2ul);
    CHECK(writes == 0ul);
    CHECK(v9x_gf108_gr_start(&card, &gr, &buffers) == 0);
    CHECK(gr.context_bytes == 0x15c00ul);
    CHECK(writes == start_writes);
    CHECK(v9x_gf108_gr_first_context(&card, &gr, &buffers, 0x06000000ul) ==
          0);
    CHECK(writes == all_writes);
    CHECK(digest == all_digest);
}

static void test_failures(void)
{
    struct v9x_gf108_gr gr;

    memset(&gr, 0, sizeof(gr));
    reset(2ul);
    registers[0x000200ul / 4ul] = 0xe011213dul;
    CHECK(v9x_gf108_gr_units(&card, &gr) != 0);
    reset(2ul);
    registers[0x409604ul / 4ul] = 0xbadf1000ul;
    CHECK(v9x_gf108_gr_units(&card, &gr) != 0);
    reset(3ul);
    CHECK(v9x_gf108_gr_units(&card, &gr) != 0);

    /* Microcode with a word missing is never started. */
    reset(2ul);
    CHECK(v9x_gf108_gr_units(&card, &gr) == 0);
    lost = 100ul;
    registers[0x409100ul / 4ul] = 0ul;
    CHECK(v9x_gf108_gr_start(&card, &gr, &buffers) != 0);
    CHECK(registers[0x409100ul / 4ul] == 0ul);
    CHECK(gr.load_port == 0x409184ul && gr.load_word == 99ul);

    reset(2ul);
    never = 0x409800ul;
    CHECK(v9x_gf108_gr_start(&card, &gr, &buffers) != 0);
    CHECK(v9x_gf108_gr_first_context(&card, &gr, &buffers, 0x06000000ul) !=
          0);
    reset(2ul);
    never = 0x409b00ul;
    CHECK(v9x_gf108_gr_start(&card, &gr, &buffers) == 0);
    CHECK(v9x_gf108_gr_first_context(&card, &gr, &buffers, 0x06000000ul) !=
          0);
}

static void test_state(void)
{
    v9x_u32 list[V9X_GF108_BUFFER_PAIRS * 2ul];
    v9x_u32 region[0x220ul / 4ul];
    v9x_u32 head[2];
    struct v9x_gf108_gr gr;
    v9x_u32 pairs;

    memset(&gr, 0, sizeof(gr));
    memset(region, 0, sizeof(region));
    gr.tpcs = 2ul;
    pairs = v9x_gf108_gr_buffer_list(&gr, &buffers, list);
    CHECK(pairs == V9X_GF108_BUFFER_PAIRS);
    CHECK(list[0] == 0x40800cul && list[1] == 0x00065080ul);
    CHECK(list[8] == 0x408004ul && list[9] == 0x00065100ul);
    CHECK(list[11] == 0x80000018ul);
    CHECK(list[16] == 0x418810ul && list[17] == 0x80006520ul);
    CHECK(list[20] == 0x405830ul && list[21] == 0x02180218ul);
    CHECK(list[23] == 0x0086fffful);
    CHECK(list[28] == 0x504d20ul && list[29] == 0x12180324ul);
    CHECK(list[30] == 0x504d44ul && list[31] == 0x0218096cul);

    v9x_gf108_gr_context_head(head, 0x06500000ul, pairs);
    CHECK(head[0] == 16ul && head[1] == 0x00065000ul);
    v9x_gf108_gr_instance(region, 0x06480000ul);
    CHECK(region[0x210ul / 4ul] == 0x06480004ul);
    CHECK(region[0x214ul / 4ul] == 0ul);
    v9x_gf108_gr_instance(region, 0ul);
    CHECK(region[0x210ul / 4ul] == 0ul);
}

static void test_2d(void)
{
    v9x_u32 push[V9X_GF108_2D_MAX_WORDS + 1ul];
    struct v9x_gf108_surface surface;
    struct v9x_gf108_surface other;
    struct v9x_gf108_area area;

    push[V9X_GF108_2D_MAX_WORDS] = 0x5a5a5a5aul;
    surface.address = 0x06200000ul;
    surface.pitch = 512ul;
    surface.width = 128ul;
    surface.height = 128ul;
    surface.bytes_per_pixel = 4ul;
    area.x = 8ul;
    area.y = 4ul;
    area.width = 64ul;
    area.height = 32ul;

    CHECK(v9x_gf108_push_2d_setup(push) == 14ul);
    CHECK(push[0] == 0x20016000ul && push[1] == 0x902dul);

    CHECK(v9x_gf108_push_2d_fill(push, &surface, &area, 0x12345678ul) ==
          20ul);
    CHECK(push[0] == 0x200a6080ul);
    /* A8R8G8B8: E6h would lose the top byte. */
    CHECK(push[1] == 0xcful && push[2] == 1ul && push[4] == 1ul);
    CHECK(push[6] == 512ul && push[10] == 0x06200000ul);
    CHECK(push[11] == 0x20036160ul && push[12] == 4ul &&
          push[13] == 0xcful && push[14] == 0x12345678ul);
    CHECK(push[15] == 0x20046180ul && push[16] == 8ul && push[17] == 4ul &&
          push[18] == 72ul && push[19] == 36ul);

    other = surface;
    other.address = 0x06210000ul;
    CHECK(v9x_gf108_push_2d_copy(push, &surface, 1ul, 2ul, &other, &area) ==
          39ul);
    CHECK(push[4] == 0x2002608cul && push[7] == 0x20056091ul);
    CHECK(push[12] == 0x06200000ul && push[23] == 0x06210000ul);
    CHECK(push[26] == 0x200c622cul && push[27] == 8ul && push[30] == 32ul);
    CHECK(push[32] == 1ul && push[34] == 1ul && push[36] == 1ul &&
          push[38] == 2ul);

    CHECK(v9x_gf108_push_idle_release(push, 0x06005000ul, 7ul) == 5ul);
    CHECK(push[0] == 0x20040004ul && push[2] == 0x06005000ul &&
          push[3] == 7ul && push[4] == 0x01000002ul);

    surface.bytes_per_pixel = 1ul;
    surface.width = 512ul;
    CHECK(v9x_gf108_push_2d_fill(push, &surface, &area, 1ul) == 20ul);
    CHECK(push[1] == 0xf3ul);
    CHECK(v9x_gf108_push_2d_copy(push, &surface, 0ul, 0ul, &other, &area) ==
          0ul);
    surface.bytes_per_pixel = 3ul;
    CHECK(v9x_gf108_push_2d_fill(push, &surface, &area, 1ul) == 0ul);
    surface.bytes_per_pixel = 2ul;
    surface.width = 257ul;
    CHECK(v9x_gf108_push_2d_fill(push, &surface, &area, 1ul) == 0ul);
    surface.width = 256ul;
    CHECK(v9x_gf108_push_2d_fill(push, &surface, &area, 1ul) == 20ul);
    CHECK(push[1] == 0xe8ul);
    surface.address += 64ul;
    CHECK(v9x_gf108_push_2d_fill(push, &surface, &area, 1ul) == 0ul);
    /* Read, 64 is enough, and a pitch on 32. */
    other = surface;
    other.address = 0x06210000ul;
    area.height = 8ul;
    CHECK(v9x_gf108_push_2d_copy(push, &surface, 0ul, 0ul, &other, &area) ==
          39ul);
    CHECK(v9x_gf108_push_2d_copy(push, &other, 0ul, 0ul, &surface, &area) ==
          0ul);
    surface.pitch = 544ul;
    CHECK(v9x_gf108_push_2d_copy(push, &surface, 0ul, 0ul, &other, &area) ==
          39ul);
    surface.address -= 32ul;
    CHECK(v9x_gf108_push_2d_copy(push, &surface, 0ul, 0ul, &other, &area) ==
          0ul);
    surface.address += 32ul;
    surface.pitch = 512ul;
    area.height = 32ul;
    surface.address -= 64ul;
    area.y = 97ul;
    CHECK(v9x_gf108_push_2d_fill(push, &surface, &area, 1ul) == 0ul);
    area.y = 96ul;
    CHECK(v9x_gf108_push_2d_fill(push, &surface, &area, 1ul) == 20ul);
    area.width = 0ul;
    CHECK(v9x_gf108_push_2d_fill(push, &surface, &area, 1ul) == 0ul);
    CHECK(push[V9X_GF108_2D_MAX_WORDS] == 0x5a5a5a5aul);
}

static void test_passes(void)
{
    v9x_u32 push[V9X_GF108_2D_MAX_WORDS];
    struct v9x_gf108_blt blt;

    /* 800x600x8, a rectangle at (3, 2): every fourth line. */
    blt.dest = 0x00200000ul + 2ul * 800ul + 3ul;
    blt.dest_pitch = 800ul;
    blt.source = 0ul;
    blt.source_pitch = 800ul;
    blt.width = 700ul;
    blt.height = 10ul;
    blt.bytes_per_pixel = 1ul;
    blt.colour = 7ul;
    CHECK(v9x_gf108_2d_passes(&blt, V9X_FALSE) == 4ul);
    CHECK(v9x_gf108_push_2d_pass(push, &blt, V9X_FALSE, 4ul, 1ul) == 20ul);
    /* Its second line starts at 963h past the surface: 63h past 900h. */
    CHECK(push[10] == 0x00200900ul && push[6] == 3200ul);
    CHECK(push[16] == 0x63ul && push[17] == 0ul && push[18] == 0x31ful);
    CHECK(push[7] == 0x31ful && push[8] == 3ul && push[19] == 3ul);
    CHECK(v9x_gf108_push_2d_pass(push, &blt, V9X_FALSE, 4ul, 3ul) == 20ul);
    CHECK(push[8] == 2ul);
    CHECK(v9x_gf108_push_2d_pass(push, &blt, V9X_FALSE, 4ul, 4ul) == 0ul);
    /* Fewer lines than passes: a line each. */
    blt.height = 3ul;
    CHECK(v9x_gf108_2d_passes(&blt, V9X_FALSE) == 3ul);
    CHECK(v9x_gf108_push_2d_pass(push, &blt, V9X_FALSE, 3ul, 2ul) == 20ul);
    CHECK((push[6] & 127ul) == 0ul && push[6] >= push[7] && push[8] == 1ul);

    /* 800x600x16 is 1600: two. Read, 1600 would do as it is. */
    blt.dest = 0x00200000ul;
    blt.dest_pitch = 1600ul;
    blt.source_pitch = 1600ul;
    blt.width = 800ul;
    blt.height = 600ul;
    blt.bytes_per_pixel = 2ul;
    CHECK(v9x_gf108_2d_passes(&blt, V9X_TRUE) == 2ul);
    CHECK(v9x_gf108_push_2d_pass(push, &blt, V9X_TRUE, 2ul, 1ul) == 39ul);
    CHECK(push[8] == 3200ul && push[12] == 1600ul && push[36] == 0ul);
    CHECK(push[19] == 3200ul && push[23] == 0x00200600ul &&
          push[27] == 0x20ul);
    blt.dest_pitch = 1664ul;
    CHECK(v9x_gf108_2d_passes(&blt, V9X_TRUE) == 1ul);
    CHECK(v9x_gf108_push_2d_pass(push, &blt, V9X_TRUE, 1ul, 0ul) == 39ul);
    CHECK(push[8] == 1600ul && push[19] == 1664ul);
    /* A source line may run past its pitch from the boundary before it. */
    blt.source = 0x20ul;
    CHECK(v9x_gf108_push_2d_pass(push, &blt, V9X_TRUE, 1ul, 0ul) == 39ul);
    CHECK(push[8] == 1600ul && push[9] == 816ul && push[12] == 0ul &&
          push[36] == 16ul);
    /* A line written may not: a whole row from 64 bytes in needs two. */
    blt.dest = 0x00200040ul;
    blt.dest_pitch = 1600ul + 64ul;
    blt.width = 832ul;
    blt.source_pitch = 1664ul;
    CHECK(v9x_gf108_2d_passes(&blt, V9X_TRUE) == 2ul);

    blt.width = 833ul;
    CHECK(v9x_gf108_2d_passes(&blt, V9X_FALSE) == 0ul);
    blt.width = 8ul;
    blt.dest = 0x00200041ul;
    CHECK(v9x_gf108_2d_passes(&blt, V9X_FALSE) == 0ul);
    blt.dest = 0x00200040ul;
    blt.dest_pitch = 1602ul;
    CHECK(v9x_gf108_2d_passes(&blt, V9X_FALSE) == 0ul);
    blt.dest_pitch = 1608ul;
    CHECK(v9x_gf108_2d_passes(&blt, V9X_FALSE) == 16ul);
    blt.height = 0ul;
    CHECK(v9x_gf108_2d_passes(&blt, V9X_FALSE) == 0ul);
}

static void test_widen(void)
{
    struct v9x_gf108_blt blt;

    blt.dest = 0x1004ul;
    blt.dest_pitch = 800ul;
    blt.source = 0x3ul;
    blt.source_pitch = 13ul;
    blt.width = 64ul;
    blt.height = 5ul;
    blt.bytes_per_pixel = 1ul;
    blt.colour = 0xffffff5aul;
    v9x_gf108_2d_widen(&blt, V9X_TRUE);
    CHECK(blt.bytes_per_pixel == 1ul && blt.width == 64ul);
    /* A fill's source does not count. */
    v9x_gf108_2d_widen(&blt, V9X_FALSE);
    CHECK(blt.bytes_per_pixel == 4ul && blt.width == 16ul);
    CHECK(blt.colour == 0x5a5a5a5aul && blt.height == 5ul);
    v9x_gf108_2d_widen(&blt, V9X_FALSE);
    CHECK(blt.bytes_per_pixel == 4ul && blt.width == 16ul);

    blt.bytes_per_pixel = 1ul;
    blt.width = 6ul;
    blt.colour = 0x12ul;
    v9x_gf108_2d_widen(&blt, V9X_FALSE);
    CHECK(blt.bytes_per_pixel == 2ul && blt.width == 3ul &&
          blt.colour == 0x1212ul);
    blt.width = 8ul;
    blt.colour = 0xabcd1234ul;
    v9x_gf108_2d_widen(&blt, V9X_FALSE);
    CHECK(blt.bytes_per_pixel == 4ul && blt.width == 4ul &&
          blt.colour == 0x12341234ul);
    blt.bytes_per_pixel = 2ul;
    blt.dest = 0x1002ul;
    v9x_gf108_2d_widen(&blt, V9X_FALSE);
    CHECK(blt.bytes_per_pixel == 2ul && blt.width == 4ul);
}

unsigned int v9x_run_gf108_gr_tests(void)
{
    registers = (v9x_u32 *)malloc(REGISTER_WORDS * sizeof(v9x_u32));
    if (registers == NULL) {
        printf("FAIL %s: no memory\n", __FILE__);
        return 1u;
    }
    test_start(1ul, 1736ul, 4899ul, 0x55df75d8ul);
    test_start(2ul, 1743ul, 4914ul, 0xc2262f7bul);
    test_failures();
    test_state();
    test_2d();
    test_passes();
    test_widen();
    free(registers);
    return failures;
}
