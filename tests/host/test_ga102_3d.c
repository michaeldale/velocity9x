#include <stdio.h>
#include <string.h>

#include "velocity9x/ga102_3d.h"
#include "velocity9x/ga102_chan.h"
#include "ga102_sh_sim.h"
#define GA102_VECTORS_3D
#include "ga102_vectors.h"

/*
 * The GA102 3D builders (src\chipsets\nvidia\ga102\ga102_3d.c): shader
 * headers and buffer registers against Mesa's and nouveau's arithmetic,
 * methods against the class header's names (ga102_vectors.h).
 */

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

#define SENTINEL 0x5a5a5a5aul
#define PROGRAM_MAX 256ul

static v9x_u32 vertex_words[PROGRAM_MAX];
static v9x_u32 pixel_words[PROGRAM_MAX];
static struct v9x_ga102_program vertex;
static struct v9x_ga102_program pixel;

static v9x_u32 header_sum(const v9x_u32 *header)
{
    v9x_u32 used = 0ul;
    v9x_u32 index;

    for (index = 0ul; index < V9X_GA102_SPH_WORDS; ++index) {
        if (header[index] != 0ul) {
            ++used;
        }
    }
    return used;
}

static void test_programs(void)
{
    CHECK(v9x_ga102_program_vertex(vertex_words, PROGRAM_MAX, &vertex) ==
          V9X_STATUS_OK);
    CHECK(vertex.words == 32ul + 5ul * 4ul && vertex.registers == 10ul);
    CHECK(vertex_words[0] == 0x00020481ul);
    CHECK(vertex_words[4] == 0x000ff000ul);
    /* Generic attributes 0 and 1 in, position and varying 0 out. */
    CHECK(vertex_words[6] == 0x000000fful);
    CHECK(vertex_words[13] == 0x000ff000ul);
    CHECK(header_sum(vertex_words) == 4ul);
    CHECK(ga102_sh_hazard(vertex_words + 32, vertex.words - 32ul) == 0ul);

    CHECK(v9x_ga102_program_pixel(pixel_words, PROGRAM_MAX, &pixel) ==
          V9X_STATUS_OK);
    CHECK(pixel.words == 32ul + 11ul * 4ul && pixel.registers == 7ul);
    CHECK(pixel_words[0] == 0x00025482ul);
    CHECK(pixel_words[5] == 0x80000000ul);
    CHECK(pixel_words[6] == 0x000000aaul);
    CHECK(pixel_words[18] == 0x0000000ful);
    CHECK(header_sum(pixel_words) == 4ul);
    CHECK(ga102_sh_hazard(pixel_words + 32, pixel.words - 32ul) == 0ul);

    CHECK(v9x_ga102_program_pixel(pixel_words, 31ul, &pixel) ==
          V9X_STATUS_INSUFFICIENT_MEMORY);
    CHECK(v9x_ga102_program_pixel(pixel_words, 75ul, &pixel) ==
          V9X_STATUS_INSUFFICIENT_MEMORY);
    CHECK(v9x_ga102_program_pixel(pixel_words, 76ul, &pixel) ==
          V9X_STATUS_OK);
}

static void test_header_flags(void)
{
    v9x_u32 header[V9X_GA102_SPH_WORDS];

    v9x_ga102_sph_init(header, V9X_GA102_SPH_PIXEL);
    v9x_ga102_sph_pixel_kill(header);
    v9x_ga102_sph_pixel_depth(header);
    v9x_ga102_sph_pixel_in(header, V9X_GA102_ATTR_GENERIC(1ul), 2ul,
                           V9X_GA102_INTERP_LINEAR);
    CHECK(header[0] == 0x0002d482ul);
    CHECK(header[19] == 2ul);
    CHECK(header[6] == 0x00000f00ul);
}

static void test_channel(void)
{
    static v9x_u32 copy[V9X_GA102_STRUCT_WORDS];
    static v9x_u32 region[V9X_GA102_STRUCT_WORDS];
    v9x_u32 index;
    v9x_u32 changed = 0ul;

    CHECK(v9x_ga102_chan_build(0x08000000ul, 0x08000000ul, 0x00400000ul,
                               1ul, 0xc0000007ul, copy,
                               V9X_GA102_STRUCT_WORDS) == V9X_STATUS_OK);
    memcpy(region, copy, sizeof region);
    CHECK(v9x_ga102_channel_graphics(region, V9X_GA102_STRUCT_WORDS,
                                     0x08100000ul) == V9X_STATUS_OK);
    CHECK(region[0x210 / 4] == 0x08100004ul);
    CHECK(region[0x214 / 4] == 0ul);
    CHECK(region[0x220 / 4] == 0ul);
    CHECK(region[0x0ac / 4] == 0x00010000ul);
    for (index = 0ul; index < V9X_GA102_STRUCT_WORDS; ++index) {
        if (region[index] != copy[index]) {
            ++changed;
        }
    }
    CHECK(changed == 2ul + (copy[0x220 / 4] != 0ul ? 1ul : 0ul));

    CHECK(v9x_ga102_channel_graphics(region, V9X_GA102_STRUCT_WORDS,
                                     0x08100100ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ga102_channel_graphics(region, 16ul, 0x08100000ul) ==
          V9X_STATUS_INSUFFICIENT_MEMORY);
}

/* Room past the largest list, to see a write beyond it. */
static v9x_u32 list[V9X_GA102_BUFFER_MAX_PAIRS * 2ul + 16ul];
static v9x_u32 pairs;

static v9x_u32 value_of(v9x_u32 address)
{
    v9x_u32 index;
    v9x_u32 found = 0ul;
    v9x_u32 value = SENTINEL;

    for (index = 0ul; index < pairs; ++index) {
        if (list[index * 2ul] == address) {
            value = list[index * 2ul + 1ul];
            ++found;
        }
    }
    CHECK(found <= 1ul);
    return value;
}

static void units_fill(struct v9x_ga102_units *units, v9x_u32 gpcs)
{
    v9x_u32 gpc;
    v9x_u32 ppc;

    memset(units, 0, sizeof *units);
    units->gpcs = gpcs;
    for (gpc = 0ul; gpc < gpcs; ++gpc) {
        for (ppc = 0ul; ppc < V9X_GA102_PPCS_PER_GPC; ++ppc) {
            units->tpcs[gpc][ppc] = 2ul;
        }
    }
}

/* Every unit's two shares inside the buffer, and no two on one entry. */
static void check_shares(const struct v9x_ga102_units *units)
{
    static v9x_u8 used[0x60000];
    v9x_u32 entries = v9x_ga102_attribute_bytes(units) / 32ul;
    v9x_u32 gpc;
    v9x_u32 ppc;
    v9x_u32 unit;
    v9x_u32 pass;
    v9x_u32 at;
    v9x_u32 end;
    v9x_u32 clash = 0ul;

    CHECK(entries <= sizeof used);
    memset(used, 0, sizeof used);
    for (gpc = 0ul; gpc < units->gpcs; ++gpc) {
        for (ppc = 0ul; ppc < V9X_GA102_PPCS_PER_GPC; ++ppc) {
            unit = 0x503000ul + gpc * 0x8000ul + ppc * 0x200ul;
            if (units->tpcs[gpc][ppc] == 0ul) {
                CHECK(value_of(unit + 0xf4ul) == SENTINEL);
                continue;
            }
            for (pass = 0ul; pass < 2ul; ++pass) {
                at = value_of(unit + (pass ? 0xf8ul : 0xf4ul));
                end = at + (pass ? 0xc00ul * units->tpcs[gpc][ppc]
                                 : value_of(unit + 0xc0ul));
                CHECK(end <= entries);
                for (; at < end && at < sizeof used; ++at) {
                    clash += used[at];
                    used[at] = 1u;
                }
            }
        }
    }
    CHECK(clash == 0ul);
}

static void test_buffers(void)
{
    struct v9x_ga102_units units;
    struct v9x_ga102_buffers buffers;
    v9x_u32 index;

    buffers.pagepool = 0x08200000ul;
    buffers.bundle = 0x08220000ul;
    buffers.attribute = 0x09000000ul;
    buffers.unknown = 0x08280000ul;

    /* The RTX 3080: 34 TPCs in 6 GPCs. Which two are missing is not known
     * yet; the size does not depend on it. */
    units_fill(&units, 6ul);
    units.tpcs[2][1] = 0ul;
    CHECK(v9x_ga102_attribute_bytes(&units) == 7222272ul);
    CHECK(v9x_ga102_buffer_list(&units, &buffers, list,
                                V9X_GA102_BUFFER_MAX_PAIRS, &pairs) ==
          V9X_STATUS_OK);
    CHECK(value_of(0x40800cul) == 0x00082000ul);
    CHECK(value_of(0x408010ul) == 0x8007d800ul);
    CHECK(value_of(0x419004ul) == 0x00082000ul);
    CHECK(value_of(0x408004ul) == 0x00082200ul);
    CHECK(value_of(0x408008ul) == 0x80000030ul);
    CHECK(value_of(0x418e24ul) == 0x00082200ul);
    CHECK(value_of(0x418e28ul) == 0x80000030ul);
    CHECK(value_of(0x4064c8ul) == 0x01801140ul);
    CHECK(value_of(0x418810ul) == 0x80009000ul);
    CHECK(value_of(0x419848ul) == 0x10009000ul);
    CHECK(value_of(0x419c2cul) == 0x10009000ul);
    CHECK(value_of(0x419e00ul) == 0x00009000ul);
    CHECK(value_of(0x419e04ul) == (0x80000000ul | (7222272ul / 128ul)));
    CHECK(value_of(0x405830ul) == 0x000004a1ul);
    CHECK(value_of(0x40585cul) == 0x00000800ul);
    CHECK(value_of(0x4064c4ul) == 0x0200fffful);
    CHECK(value_of(0x5030c0ul) == 0xd28ul * 2ul);
    CHECK(value_of(0x5030f0ul) == 0x4a1ul * 2ul);
    CHECK(value_of(0x5030e4ul) == 0x800ul * 2ul);
    CHECK(value_of(0x5030f4ul) == 0xc00ul * 34ul);
    CHECK(value_of(0x5030f8ul) == 0ul);
    CHECK(value_of(0x418ea0ul) == 0x4a1ul * 2ul);
    CHECK(value_of(0x418ea0ul + 7ul * 4ul) == SENTINEL);
    CHECK(value_of(0x418ea0ul + 17ul * 4ul) == 0x4a1ul * 2ul);
    CHECK(value_of(0x4181e4ul) == 0x100ul);
    CHECK(value_of(0x41befcul) == 0x100ul);
    CHECK(value_of(0x408070ul) == 0x00082800ul);
    CHECK(value_of(0x408074ul) == 0x00000800ul);
    CHECK(value_of(0x419034ul) == 0x00082800ul);
    check_shares(&units);

    /* A full chip fills the list exactly. */
    units_fill(&units, V9X_GA102_MAX_GPCS);
    for (index = 0ul; index < sizeof(list) / sizeof(list[0]); ++index) {
        list[index] = SENTINEL;
    }
    CHECK(v9x_ga102_buffer_list(&units, &buffers, list,
                                V9X_GA102_BUFFER_MAX_PAIRS, &pairs) ==
          V9X_STATUS_OK);
    CHECK(pairs == V9X_GA102_BUFFER_MAX_PAIRS);
    CHECK(list[V9X_GA102_BUFFER_MAX_PAIRS * 2ul] == SENTINEL);
    check_shares(&units);

    CHECK(v9x_ga102_buffer_list(&units, &buffers, list,
                                V9X_GA102_BUFFER_MAX_PAIRS - 1ul, &pairs) ==
          V9X_STATUS_INSUFFICIENT_MEMORY);
    buffers.bundle += 0x100ul;
    CHECK(v9x_ga102_buffer_list(&units, &buffers, list,
                                V9X_GA102_BUFFER_MAX_PAIRS, &pairs) ==
          V9X_STATUS_INVALID_ARGUMENT);
    units.tpcs[0][0] = 3ul;
    CHECK(v9x_ga102_attribute_bytes(&units) == 0ul);
    units_fill(&units, 0ul);
    CHECK(v9x_ga102_attribute_bytes(&units) == 0ul);
}

/* Unpacks incrementing headers and compares each method and value. */
static void check_push(const struct v9x_ga102_push *push, v9x_u32 subchannel,
                       const v9x_u32 (*expected)[2], v9x_u32 count)
{
    v9x_u32 at = 0ul;
    v9x_u32 seen = 0ul;
    v9x_u32 method;
    v9x_u32 left;

    CHECK(!push->overflow);
    while (at < push->count) {
        CHECK((push->words[at] & 0xe000f000ul) ==
              (0x20000000ul | (subchannel << 13)));
        method = (push->words[at] & 0xffful) << 2;
        left = (push->words[at] >> 16) & 0x1ffful;
        ++at;
        CHECK(left != 0ul && at + left <= push->count);
        for (; left != 0ul && at < push->count; --left) {
            if (seen >= count || expected[seen][0] != method ||
                expected[seen][1] != push->words[at]) {
                printf("FAIL ga102 method %lu: %04lx = %08lx\n",
                       (unsigned long)seen, (unsigned long)method,
                       (unsigned long)push->words[at]);
                ++failures;
            }
            ++seen;
            ++at;
            method += 4ul;
        }
    }
    CHECK(seen == count);
}

static void test_push(void)
{
    static const v9x_u32 rgba[4] = {
        0ul, 0x3f000000ul, 0x3f800000ul, 0x3f800000ul
    };
    static v9x_u32 words[256];
    struct v9x_ga102_push push;
    struct v9x_ga102_target target;

    v9x_ga102_push_init(&push, words, 256ul);
    v9x_ga102_push_3d_setup(&push);
    check_push(&push, 0ul, ga102_3d_state,
               sizeof(ga102_3d_state) / sizeof(ga102_3d_state[0]));

    target.address = 0x08400000ul;
    target.pitch = 4096ul;
    target.width = 1024ul;
    target.height = 768ul;
    target.tiled = 0ul;
    v9x_ga102_push_init(&push, words, 256ul);
    CHECK(v9x_ga102_push_target(&push, &target) == V9X_STATUS_OK);
    CHECK(v9x_ga102_push_programs(&push, 0x08300000ul, &vertex,
                                  0x08300400ul, &pixel) == V9X_STATUS_OK);
    v9x_ga102_push_clear(&push, rgba);
    CHECK(v9x_ga102_push_triangles(&push, 0x08301000ul, 3ul) ==
          V9X_STATUS_OK);
    {
        v9x_u32 at = push.count;

        v9x_ga102_push_pixel_count(&push, 1ul);
        v9x_ga102_push_pixel_report(&push, 0x08fc0010ul, 7ul);
        CHECK(push.count == at + 7ul && push.words[at] == 0x20010545ul &&
              push.words[at + 1ul] == 1ul &&
              push.words[at + 2ul] == 0x200406c0ul &&
              push.words[at + 4ul] == 0x08fc0010ul &&
              push.words[at + 5ul] == 7ul &&
              push.words[at + 6ul] == 0x0100f002ul);
        push.count = at;
    }
    v9x_ga102_push_3d_release(&push, 0x08009000ul, 0x12345678ul);
    check_push(&push, 0ul, ga102_3d_draw,
               sizeof(ga102_3d_draw) / sizeof(ga102_3d_draw[0]));

    /* Half of an odd size, as a float: 0.5 and 2.5. */
    target.width = 1ul;
    target.height = 5ul;
    v9x_ga102_push_init(&push, words, 256ul);
    CHECK(v9x_ga102_push_target(&push, &target) == V9X_STATUS_OK);
    CHECK(words[14] == 0x3f000000ul && words[15] == 0x40200000ul);

    target.pitch = 4100ul;
    CHECK(v9x_ga102_push_target(&push, &target) ==
          V9X_STATUS_INVALID_ARGUMENT);
    target.pitch = 4096ul;
    target.width = 1025ul;
    CHECK(v9x_ga102_push_target(&push, &target) ==
          V9X_STATUS_INVALID_ARGUMENT);
    target.width = 0ul;
    CHECK(v9x_ga102_push_target(&push, &target) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ga102_push_programs(&push, 0x08300040ul, &vertex,
                                  0x08300400ul, &pixel) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ga102_push_triangles(&push, 0x08301000ul, 4ul) ==
          V9X_STATUS_INVALID_ARGUMENT);

    words[5] = SENTINEL;
    v9x_ga102_push_init(&push, words, 5ul);
    v9x_ga102_push_3d_setup(&push);
    CHECK(push.overflow && push.count == 5ul && words[5] == SENTINEL);
}

/* The rectangle fill and clear: words, then what is refused. */
static void test_rects(void)
{
    static const v9x_u32 rgba[4] = {
        0ul, 0x3f000000ul, 0x3f800000ul, 0x3f800000ul
    };
    static const struct v9x_ga102_rect bad[] = {
        { 3ul, 5ul, 3ul, 700ul },     /* empty */
        { 3ul, 5ul, 1024ul, 5ul },
        { 4ul, 5ul, 3ul, 700ul },     /* turned round */
        { 3ul, 5ul, 1025ul, 700ul },  /* past the target */
        { 3ul, 5ul, 1024ul, 769ul }
    };
    static v9x_u32 words[64];
    struct v9x_ga102_push push;
    struct v9x_ga102_target target;
    struct v9x_ga102_rect rect;
    v9x_u32 index;

    target.address = 0x08400000ul;
    target.pitch = 4096ul;
    target.width = 1024ul;
    target.height = 768ul;
    target.tiled = 0ul;
    rect.x0 = 3ul;
    rect.y0 = 5ul;
    rect.x1 = 1024ul;
    rect.y1 = 700ul;

    v9x_ga102_push_init(&push, words, 64ul);
    v9x_ga102_push_2d_setup(&push);
    CHECK(v9x_ga102_push_2d_fill(&push, &target, &rect, 0x80c04020ul) ==
          V9X_STATUS_OK);
    check_push(&push, 3ul, ga102_2d_fill,
               sizeof(ga102_2d_fill) / sizeof(ga102_2d_fill[0]));

    v9x_ga102_push_init(&push, words, 64ul);
    CHECK(v9x_ga102_push_clear_rect(&push, &target, &rect, rgba) ==
          V9X_STATUS_OK);
    check_push(&push, 0ul, ga102_3d_clear_rect,
               sizeof(ga102_3d_clear_rect) / sizeof(ga102_3d_clear_rect[0]));

    /* The words the copy engine's channel has run (ga102_chan.c). */
    v9x_ga102_push_init(&push, words, 64ul);
    v9x_ga102_push_release(&push, 0x08209000ul, 0x12345678ul);
    CHECK(push.count == v9x_ga102_push_host_release(words + 32, 0x08209000ul,
                                                    0x12345678ul));
    CHECK(memcmp(words, words + 32, (size_t)push.count * 4u) == 0);

    for (index = 0ul; index < sizeof(bad) / sizeof(bad[0]); ++index) {
        v9x_ga102_push_init(&push, words, 64ul);
        CHECK(v9x_ga102_push_2d_fill(&push, &target, &bad[index], 0ul) ==
              V9X_STATUS_INVALID_ARGUMENT);
        CHECK(v9x_ga102_push_clear_rect(&push, &target, &bad[index], rgba) ==
              V9X_STATUS_INVALID_ARGUMENT);
        CHECK(push.count == 0ul);
    }
    target.address += 64ul;
    CHECK(v9x_ga102_push_2d_fill(&push, &target, &rect, 0ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

static void test_textured_program(void)
{
    static v9x_u32 words[PROGRAM_MAX];
    struct v9x_ga102_program program;

    CHECK(v9x_ga102_program_pixel_texture(words, PROGRAM_MAX, &program) ==
          V9X_STATUS_OK);
    CHECK(program.words == 32ul + 8ul * 4ul && program.registers == 9ul);
    CHECK(words[0] == 0x00025482ul);
    /* Two words of varying 0, perspective. */
    CHECK(words[6] == 0x0000000aul);
    CHECK(words[18] == 0x0000000ful);
    CHECK(header_sum(words) == 4ul);
    CHECK(ga102_sh_hazard(words + 32, program.words - 32ul) == 0ul);
    CHECK(v9x_ga102_program_pixel_texture(words, 63ul, &program) ==
          V9X_STATUS_INSUFFICIENT_MEMORY);
}

/* The tiled target with its Z buffer: words, then what is refused. */
static void test_depth(void)
{
    static v9x_u32 words[128];
    struct v9x_ga102_push push;
    struct v9x_ga102_target target;

    target.address = 0x0a270000ul;
    target.pitch = 448ul;
    target.width = 100ul;
    target.height = 130ul;
    target.tiled = 1ul;
    v9x_ga102_push_init(&push, words, 128ul);
    CHECK(v9x_ga102_push_target(&push, &target) == V9X_STATUS_OK);
    CHECK(v9x_ga102_push_depth_target(&push, &target, 0x0a290000ul) ==
          V9X_STATUS_OK);
    v9x_ga102_push_clear_depth(&push, 0x3f800000ul);
    CHECK(v9x_ga102_push_depth_state(&push, V9X_GA102_DEPTH_LESS, 1ul) ==
          V9X_STATUS_OK);
    CHECK(v9x_ga102_push_depth_state(&push, V9X_GA102_DEPTH_OFF, 0ul) ==
          V9X_STATUS_OK);
    check_push(&push, 0ul, ga102_3d_depth,
               sizeof(ga102_3d_depth) / sizeof(ga102_3d_depth[0]));

    push.count = 0ul;
    CHECK(v9x_ga102_push_depth_state(&push, 9ul, 1ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    /* The chip does not write Z with the compare off. */
    CHECK(v9x_ga102_push_depth_state(&push, V9X_GA102_DEPTH_OFF, 1ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ga102_push_depth_target(&push, &target, 0x0a291000ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    target.address += 0x1000ul;
    CHECK(v9x_ga102_push_target(&push, &target) ==
          V9X_STATUS_INVALID_ARGUMENT);
    target.address -= 0x1000ul;
    target.pitch = 416ul;
    CHECK(v9x_ga102_push_target(&push, &target) ==
          V9X_STATUS_INVALID_ARGUMENT);
    /* There is no Z beside a linear target. */
    target.pitch = 512ul;
    target.tiled = 0ul;
    CHECK(v9x_ga102_push_depth_target(&push, &target, 0x0a290000ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(push.count == 0ul);
}

static void test_textures(void)
{
    static v9x_u32 words[64];
    v9x_u32 table[8];
    struct v9x_ga102_push push;
    struct v9x_ga102_target texture;

    v9x_ga102_push_init(&push, words, 64ul);
    CHECK(v9x_ga102_push_textures(&push, 0x08302000ul, 0x08303000ul, 3ul) ==
          V9X_STATUS_OK);
    CHECK(v9x_ga102_push_constants(&push, 0x08301800ul, 256ul) ==
          V9X_STATUS_OK);
    check_push(&push, 0ul, ga102_3d_textures,
               sizeof(ga102_3d_textures) / sizeof(ga102_3d_textures[0]));

    push.count = 0ul;
    CHECK(v9x_ga102_push_textures(&push, 0x08302010ul, 0x08303000ul, 3ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ga102_push_textures(&push, 0x08302000ul, 0x08303000ul, 0ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ga102_push_constants(&push, 0x08301880ul, 256ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ga102_push_constants(&push, 0x08301800ul, 0x10010ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(push.count == 0ul);

    texture.address = 0x08304000ul;
    texture.pitch = 384ul;
    texture.width = 64ul;
    texture.height = 32ul;
    texture.tiled = 0ul;
    CHECK(v9x_ga102_texture_header(table, &texture) == V9X_STATUS_OK);
    CHECK(memcmp(table, ga102_texture_header, sizeof table) == 0);
    texture.tiled = 1ul;
    CHECK(v9x_ga102_texture_header(table, &texture) ==
          V9X_STATUS_INVALID_ARGUMENT);
    v9x_ga102_sampler_point(table);
    CHECK(memcmp(table, ga102_sampler, sizeof table) == 0);
    /* The sampler's number above the header's (nvk_descriptor_types.h). */
    table[0] = V9X_GA102_TEXTURE_HANDLE(5ul, 3ul);
    CHECK(table[0] == 0x00300005ul);
}

/* Mesa's nil_copy.rs, for_each_gob_line of CopyGOBTuring2D: where in the
 * 512 bytes the first 16 bytes of columns 0 and 16 of each line go. */
static void test_tiles(void)
{
    static const v9x_u32 lines[8][2] = {
        { 0x00ul, 0x40ul }, { 0x10ul, 0x50ul }, { 0x20ul, 0x60ul },
        { 0x30ul, 0x70ul }, { 0x80ul, 0xc0ul }, { 0x90ul, 0xd0ul },
        { 0xa0ul, 0xe0ul }, { 0xb0ul, 0xf0ul }
    };
    static v9x_u8 seen[0x4000];
    v9x_u32 x;
    v9x_u32 y;
    v9x_u32 at;

    for (y = 0ul; y < 8ul; ++y) {
        for (x = 0ul; x < 16ul; ++x) {
            at = lines[y][(x / 4ul) & 1ul] + (x / 8ul) * 0x100ul +
                 (x & 3ul) * 4ul;
            CHECK(v9x_ga102_tiled_offset(128ul, x, y) == at);
        }
    }
    /* The next tile across is a block on; the next one down follows. */
    CHECK(v9x_ga102_tiled_offset(128ul, 16ul, 0ul) == 0x2000ul);
    CHECK(v9x_ga102_tiled_offset(128ul, 0ul, 8ul) == 0x200ul);
    CHECK(v9x_ga102_tiled_offset(128ul, 0ul, 128ul) == 0x4000ul);
    /* Every place once. */
    for (y = 0ul; y < 128ul; ++y) {
        for (x = 0ul; x < 32ul; ++x) {
            at = v9x_ga102_tiled_offset(128ul, x, y);
            CHECK(at < sizeof seen && (at & 3ul) == 0ul && seen[at] == 0u);
            if (at < sizeof seen) {
                seen[at] = 1u;
            }
        }
    }
}

static void test_copy(void)
{
    static v9x_u32 words[64];
    struct v9x_ga102_push push;
    struct v9x_ga102_target source;
    struct v9x_ga102_target dest;
    struct v9x_ga102_rect rect;

    source.address = 0x0a270000ul;
    source.pitch = 448ul;
    source.width = 100ul;
    source.height = 130ul;
    source.tiled = 1ul;
    dest = source;
    dest.address = 0x08270000ul;
    dest.pitch = 512ul;
    dest.tiled = 0ul;
    rect.x0 = 3ul;
    rect.y0 = 5ul;
    rect.x1 = 93ul;
    rect.y1 = 125ul;
    v9x_ga102_push_init(&push, words, 64ul);
    CHECK(v9x_ga102_push_2d_copy(&push, &source, &dest, &rect) ==
          V9X_STATUS_OK);
    check_push(&push, 3ul, ga102_2d_copy,
               sizeof(ga102_2d_copy) / sizeof(ga102_2d_copy[0]));
    push.count = 0ul;
    dest.width = 92ul;
    CHECK(v9x_ga102_push_2d_copy(&push, &source, &dest, &rect) ==
          V9X_STATUS_INVALID_ARGUMENT);
    /* The fill is for linear surfaces. */
    CHECK(v9x_ga102_push_2d_fill(&push, &source, &rect, 0ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(push.count == 0ul);
}

/* gf100_gr_chan_bind's words, and nothing else changed. */
static void test_state_bind(void)
{
    static const v9x_u32 expected[][2] = {
        { 0x10ul, 149ul }, { 0x14ul, 0x08250000ul }, { 0x18ul, 0ul },
        { 0x1cul, 1ul }, { 0x20ul, 0ul }, { 0x28ul, 0ul }, { 0x2cul, 0ul },
        { 0xf4ul, 0ul }, { 0xf8ul, 0ul }
    };
    v9x_u32 state[V9X_GA102_STATE_HEAD_WORDS];
    v9x_u32 index;
    v9x_u32 row;

    for (index = 0ul; index < V9X_GA102_STATE_HEAD_WORDS; ++index) {
        state[index] = SENTINEL;
    }
    CHECK(v9x_ga102_state_bind(state, V9X_GA102_STATE_HEAD_WORDS,
                               0x08250000ul, 149ul) == V9X_STATUS_OK);
    for (row = 0ul; row < sizeof(expected) / sizeof(expected[0]); ++row) {
        CHECK(state[expected[row][0] / 4ul] == expected[row][1]);
        state[expected[row][0] / 4ul] = SENTINEL;
    }
    for (index = 0ul; index < V9X_GA102_STATE_HEAD_WORDS; ++index) {
        CHECK(state[index] == SENTINEL);
    }

    CHECK(v9x_ga102_state_bind(state, V9X_GA102_STATE_HEAD_WORDS - 1ul,
                               0x08250000ul, 149ul) ==
          V9X_STATUS_INSUFFICIENT_MEMORY);
    CHECK(v9x_ga102_state_bind(state, V9X_GA102_STATE_HEAD_WORDS,
                               0x08250080ul, 149ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ga102_state_bind(state, V9X_GA102_STATE_HEAD_WORDS,
                               0x08250000ul, 0ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

unsigned int v9x_run_ga102_3d_tests(void)
{
    failures = 0u;
    test_programs();
    test_header_flags();
    test_channel();
    test_buffers();
    test_push();
    test_rects();
    test_textured_program();
    test_depth();
    test_textures();
    test_tiles();
    test_copy();
    test_state_bind();
    return failures;
}
