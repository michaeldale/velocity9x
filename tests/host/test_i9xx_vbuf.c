/*
 * Gen3 vertices from a buffer (docs\plans\gen3-vertex-buffers.md): the
 * packets against the dwords the netbook drew from on 2026-12-22, the
 * decoder's licence and every refusal it owes, the copy against the run
 * builders' own rules, and the arena they come from.
 */
#include <stdio.h>
#include <string.h>

#include "velocity9x/intel_gen3_3d.h"
#include "velocity9x/i9xx_vbuf.h"
#include "velocity9x/i9xx_pool.h"
#include "velocity9x/intel_gma.h"

static unsigned int failures = 0u;

#define CHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #expression); \
        ++failures; \
    } \
} while (0)

#define MIB       0x00100000ul
#define ONE       0x3f800000ul
#define HALF      0x3f000000ul
#define INFINITE  0x7f800000ul
#define NOT_A_NUM 0x7fc00000ul

#define TARGET    0x00200000ul
#define PITCH     1024ul
#define WIDTH     512ul
#define HEIGHT    384ul
#define BUFFER    0x02700000ul

/* The packets, dword for dword as the probe sent them. */
static void test_packets(void)
{
    static const v9x_u16 list[6] = { 100u, 101u, 102u, 103u, 104u, 105u };
    static const v9x_u16 strip[5] = { 10u, 11u, 12u, 13u, 14u };
    v9x_u32 stream[16];
    v9x_u32 written = 99ul;

    CHECK(v9x_i9xx_build_vertex_buffer(BUFFER, 8ul, stream, 16ul, &written) ==
          V9X_STATUS_OK);
    CHECK(written == V9X_I9XX_VBUF_STATE_DWORDS);
    CHECK(stream[0] == 0x7d040031ul && stream[1] == BUFFER &&
          stream[2] == 0x08080000ul);
    /* Bit 0 turns the chip's cache invalidate off, bit 1 is not an
     * address, and bits 28 up do not fit the field. */
    CHECK(v9x_i9xx_build_vertex_buffer(BUFFER + 1ul, 8ul, stream, 16ul,
                                       &written) != V9X_STATUS_OK);
    CHECK(written == 0ul);
    CHECK(v9x_i9xx_build_vertex_buffer(BUFFER + 2ul, 8ul, stream, 16ul,
                                       &written) != V9X_STATUS_OK);
    CHECK(v9x_i9xx_build_vertex_buffer(0x10000000ul, 8ul, stream, 16ul,
                                       &written) != V9X_STATUS_OK);
    CHECK(v9x_i9xx_build_vertex_buffer(BUFFER, 0ul, stream, 16ul,
                                       &written) != V9X_STATUS_OK);
    CHECK(v9x_i9xx_build_vertex_buffer(BUFFER, 64ul, stream, 16ul,
                                       &written) != V9X_STATUS_OK);
    CHECK(v9x_i9xx_build_vertex_buffer(BUFFER, 8ul, stream, 2ul,
                                       &written) != V9X_STATUS_OK);

    CHECK(v9x_i9xx_build_sequential(96ul, 192ul, stream, 16ul, &written) ==
          V9X_STATUS_OK);
    CHECK(written == 2ul && stream[0] == 0x7f8000c0ul && stream[1] == 96ul);
    CHECK(v9x_i9xx_build_sequential(0ul, 4ul, stream, 16ul, &written) !=
          V9X_STATUS_OK);
    CHECK(v9x_i9xx_build_sequential(0ul, 0ul, stream, 16ul, &written) !=
          V9X_STATUS_OK);
    CHECK(v9x_i9xx_build_sequential(0ul, 1539ul, stream, 16ul, &written) !=
          V9X_STATUS_OK);
    CHECK(v9x_i9xx_build_sequential(65535ul, 3ul, stream, 16ul, &written) !=
          V9X_STATUS_OK);
    CHECK(v9x_i9xx_build_sequential(0ul, 3ul, stream, 1ul, &written) !=
          V9X_STATUS_OK);

    /* Two triangles: three dwords of indices, first in the low half. */
    CHECK(v9x_i9xx_build_indexed(list, 0ul, 2ul, 0, 100ul, stream, 16ul,
                                 &written) == V9X_STATUS_OK);
    CHECK(written == 4ul && stream[0] == 0x7f820006ul &&
          stream[1] == 0x00010000ul && stream[2] == 0x00030002ul &&
          stream[3] == 0x00050004ul);
    /* The second alone: an odd count, the last high half zero. */
    CHECK(v9x_i9xx_build_indexed(list, 1ul, 1ul, 0, 100ul, stream, 16ul,
                                 &written) == V9X_STATUS_OK);
    CHECK(written == 3ul && stream[0] == 0x7f820003ul &&
          stream[1] == 0x00040003ul && stream[2] == 0x00000005ul);
    /* A strip unrolled: 0 1 2, then 1 3 2 (the core's swap), then 2 3 4. */
    CHECK(v9x_i9xx_build_indexed(strip, 0ul, 3ul, 1, 10ul, stream, 16ul,
                                 &written) == V9X_STATUS_OK);
    CHECK(written == 6ul && stream[0] == 0x7f820009ul);
    CHECK((stream[1] & 0xfffful) == 0ul && (stream[1] >> 16) == 1ul &&
          (stream[2] & 0xfffful) == 2ul);
    CHECK((stream[2] >> 16) == 1ul && (stream[3] & 0xfffful) == 3ul &&
          (stream[3] >> 16) == 2ul);
    CHECK((stream[4] & 0xfffful) == 2ul && (stream[4] >> 16) == 3ul &&
          stream[5] == 4ul);
    /* A strip's piece keeps the parity of the whole strip. */
    CHECK(v9x_i9xx_build_indexed(strip, 1ul, 1ul, 1, 10ul, stream, 16ul,
                                 &written) == V9X_STATUS_OK);
    CHECK(stream[1] == 0x00030001ul && stream[2] == 2ul);

    CHECK(v9x_i9xx_build_indexed(list, 0ul, 0ul, 0, 0ul, stream, 16ul,
                                 &written) != V9X_STATUS_OK);
    CHECK(v9x_i9xx_build_indexed(list, 0ul, 513ul, 0, 0ul, stream, 16ul,
                                 &written) != V9X_STATUS_OK);
    CHECK(v9x_i9xx_build_indexed(list, 0ul, 2ul, 0, 0ul, stream, 3ul,
                                 &written) != V9X_STATUS_OK);
    /* An index under the rebase would wrap to a vertex far past the pool. */
    CHECK(v9x_i9xx_build_indexed(list, 0ul, 2ul, 0, 101ul, stream, 16ul,
                                 &written) != V9X_STATUS_OK);
    CHECK(written == 0ul);
}

/* A runtime stream up to its primitive, untextured. */
static v9x_u32 head(v9x_u32 *stream, struct v9x_i9xx_decode_limits *limits)
{
    v9x_u32 at = 0ul;
    v9x_u32 produced = 0ul;

    v9x_i9xx_decode_limits_clear(limits);
    limits->target_offset = TARGET;
    limits->target_bytes = PITCH * HEIGHT;
    limits->target_pitch = PITCH;
    limits->target_width = WIDTH;
    limits->target_height = HEIGHT;
    limits->kind = V9X_I9XX_SCENE_RUNTIME;
    stream[at++] = V9X_I9XX_MI_FLUSH_READ;
    CHECK(v9x_i9xx_build_runtime_state(
              TARGET, PITCH, WIDTH, HEIGHT, 0, 0ul, 0ul, 0ul,
              V9X_I9XX_COMPAREFUNC_LESS, 0ul, 0ul, 0ul, 0ul, stream + at,
              200ul, &produced) == V9X_STATUS_OK);
    at += produced;
    CHECK(v9x_i9xx_build_fragment_program(stream + at, 100ul, &produced) ==
          V9X_STATUS_OK);
    at += produced;
    return at;
}

static v9x_u16 decode(const v9x_u32 *stream, v9x_u32 count,
                      const struct v9x_i9xx_decode_limits *limits)
{
    v9x_u32 rejected = 0ul;

    return v9x_i9xx_decode_phase5_stream(stream, count, limits, &rejected);
}

/* The state block's S4, by the packet that loads it. */
static v9x_u32 s4_of(const v9x_u32 *stream, v9x_u32 count)
{
    v9x_u32 at;

    for (at = 0ul; at < count; ++at) {
        if (stream[at] == 0x7d0407c4ul) {
            return at + 3ul;
        }
    }
    return count;
}

static void test_decoder(void)
{
    static const v9x_u16 list[9] = { 0u, 1u, 2u, 2u, 1u, 3u, 0u, 2u, 3u };
    struct v9x_i9xx_decode_limits limits;
    struct v9x_i9xx_decode_limits wrong;
    v9x_u32 stream[400];
    v9x_u32 saved;
    v9x_u32 state;
    v9x_u32 load;
    v9x_u32 prim;
    v9x_u32 at;
    v9x_u32 produced = 0ul;

    state = head(stream, &limits);
    load = state;
    CHECK(v9x_i9xx_build_vertex_buffer(BUFFER, V9X_I9XX_VERTEX_DWORDS,
                                       stream + load, 16ul, &produced) ==
          V9X_STATUS_OK);
    prim = load + produced;
    CHECK(v9x_i9xx_build_indexed(list, 0ul, 3ul, 0, 0ul, stream + prim,
                                 100ul, &produced) == V9X_STATUS_OK);
    at = prim + produced;
    stream[at++] = V9X_I9XX_MI_FLUSH;

    /* No buffer declared: neither the load nor the draw. */
    CHECK(decode(stream, at, &limits) != V9X_I9XX_P5_OK);
    limits.vertex_base = BUFFER;
    limits.vertex_bytes = 4ul * V9X_I9XX_VERTEX_DWORDS * 4ul;
    limits.vertex_count = 4ul;
    CHECK(decode(stream, at, &limits) == V9X_I9XX_P5_OK);

    /* The region: too short by one vertex, another place, another pitch. */
    wrong = limits;
    wrong.vertex_bytes -= 4ul;
    CHECK(decode(stream, at, &wrong) != V9X_I9XX_P5_OK);
    wrong = limits;
    wrong.vertex_base += 64ul;
    CHECK(decode(stream, at, &wrong) != V9X_I9XX_P5_OK);
    wrong = limits;
    wrong.vertex_count = 65537ul;
    wrong.vertex_bytes = 0x02000000ul;
    CHECK(decode(stream, at, &wrong) != V9X_I9XX_P5_OK);
    wrong = limits;
    wrong.kind = V9X_I9XX_SCENE_PLAIN;
    CHECK(decode(stream, at, &wrong) != V9X_I9XX_P5_OK);
    saved = stream[load + 1ul];
    stream[load + 1ul] = saved | 1ul;
    CHECK(decode(stream, at, &limits) != V9X_I9XX_P5_OK);
    stream[load + 1ul] = saved;
    saved = stream[load + 2ul];
    stream[load + 2ul] = 0x08080000ul;
    CHECK(decode(stream, at, &limits) != V9X_I9XX_P5_OK);
    stream[load + 2ul] = saved;

    /* An index at the count; the count itself odd, or not the packet's. */
    wrong = limits;
    wrong.vertex_count = 3ul;
    CHECK(decode(stream, at, &wrong) == V9X_I9XX_P5_VERTEX_RANGE);
    saved = stream[prim];
    stream[prim] = saved - 1ul;
    CHECK(decode(stream, at, &limits) != V9X_I9XX_P5_OK);
    stream[prim] = 0x7f820000ul;
    CHECK(decode(stream, at, &limits) != V9X_I9XX_P5_OK);
    stream[prim] = 0x7f820000ul | 1539ul;
    CHECK(decode(stream, at, &limits) != V9X_I9XX_P5_OK);
    stream[prim] = 0x7f820000ul | 300ul;
    CHECK(decode(stream, at, &limits) != V9X_I9XX_P5_OK);
    stream[prim] = saved | 0x00010000ul;
    CHECK(decode(stream, at, &limits) != V9X_I9XX_P5_OK);
    /* A strip, in the primitive type's field. */
    stream[prim] = saved | 0x00040000ul;
    CHECK(decode(stream, at, &limits) != V9X_I9XX_P5_OK);
    stream[prim] = saved;
    /* Nine indices end in a low half; the high one must say nothing. */
    stream[prim + 5ul] |= 0x00010000ul;
    CHECK(decode(stream, at, &limits) != V9X_I9XX_P5_OK);
    stream[prim + 5ul] &= 0x0000fffful;
    CHECK(decode(stream, at, &limits) == V9X_I9XX_P5_OK);

    /* The draw without its load reads whatever S0 last was. */
    saved = stream[load];
    stream[load] = V9X_I9XX_MI_NOOP;
    stream[load + 1ul] = V9X_I9XX_MI_NOOP;
    stream[load + 2ul] = V9X_I9XX_MI_NOOP;
    CHECK(decode(stream, at, &limits) == V9X_I9XX_P5_MISSING_PACKET);
    CHECK(v9x_i9xx_build_vertex_buffer(BUFFER, V9X_I9XX_VERTEX_DWORDS,
                                       stream + load, 16ul, &produced) ==
          V9X_STATUS_OK);
    CHECK(stream[load] == saved);

    /* The cull is the declared one and nothing else, BOTH never. */
    CHECK(v9x_i9xx_cull_state(stream + 1, 5ul, V9X_I9XX_S4_CULLMODE_CW) !=
          V9X_STATUS_OK);
    {
        v9x_u32 s4 = s4_of(stream, at);
        v9x_u32 block = s4 + 3ul - 1ul;     /* from stream[1] through S6 */

        CHECK(s4 < at);
        saved = stream[s4];
        CHECK(v9x_i9xx_cull_state(stream + 1, block, 0ul) != V9X_STATUS_OK);
        CHECK(v9x_i9xx_cull_state(stream + 1, block,
                                  V9X_I9XX_S4_CULLMODE_NONE) !=
              V9X_STATUS_OK);
        CHECK(stream[s4] == saved);
        CHECK(v9x_i9xx_cull_state(stream + 1, block,
                                  V9X_I9XX_S4_CULLMODE_CW) == V9X_STATUS_OK);
        CHECK((stream[s4] ^ saved) == 0x00006000ul);
        CHECK(decode(stream, at, &limits) != V9X_I9XX_P5_OK);
        limits.cull = V9X_I9XX_S4_CULLMODE_CW;
        CHECK(decode(stream, at, &limits) == V9X_I9XX_P5_OK);
        limits.cull = V9X_I9XX_S4_CULLMODE_CCW;
        CHECK(decode(stream, at, &limits) != V9X_I9XX_P5_OK);
        CHECK(v9x_i9xx_cull_state(stream + 1, block,
                                  V9X_I9XX_S4_CULLMODE_CCW) ==
              V9X_STATUS_OK);
        CHECK(decode(stream, at, &limits) == V9X_I9XX_P5_OK);
        stream[s4] &= ~V9X_I9XX_S4_CULLMODE_MASK;
        CHECK(decode(stream, at, &limits) != V9X_I9XX_P5_OK);
        limits.cull = 0ul;
        CHECK(decode(stream, at, &limits) != V9X_I9XX_P5_OK);
        limits.cull = V9X_I9XX_S4_CULLMODE_NONE;
        stream[s4] = saved;
        CHECK(decode(stream, at, &limits) != V9X_I9XX_P5_OK);
        limits.cull = 0ul;
        CHECK(decode(stream, at, &limits) == V9X_I9XX_P5_OK);
    }

    /* The sequential draw: to the last vertex and not one past it. */
    limits.vertex_count = 6ul;
    limits.vertex_bytes = 6ul * V9X_I9XX_VERTEX_DWORDS * 4ul;
    CHECK(v9x_i9xx_build_sequential(3ul, 3ul, stream + prim, 100ul,
                                    &produced) == V9X_STATUS_OK);
    at = prim + produced;
    CHECK(decode(stream, at, &limits) == V9X_I9XX_P5_OK);
    stream[prim + 1ul] = 4ul;
    CHECK(decode(stream, at, &limits) == V9X_I9XX_P5_VERTEX_RANGE);
    stream[prim + 1ul] = 0xfffffffful;
    CHECK(decode(stream, at, &limits) == V9X_I9XX_P5_VERTEX_RANGE);
    stream[prim + 1ul] = 0ul;
    CHECK(decode(stream, prim + 1ul, &limits) != V9X_I9XX_P5_OK);

    /* A declared buffer and an inline draw: two answers to where the
     * vertices are. */
    {
        v9x_u32 xyzw[12];
        v9x_u32 colors[3];
        v9x_u32 n;

        for (n = 0ul; n < 3ul; ++n) {
            xyzw[n * 4ul] = 0x43200000ul;
            xyzw[n * 4ul + 1ul] = 0x42f00000ul;
            xyzw[n * 4ul + 2ul] = 0ul;
            xyzw[n * 4ul + 3ul] = ONE;
            colors[n] = 0ul;
        }
        CHECK(v9x_i9xx_build_runtime_run(xyzw, colors, 1ul, WIDTH, HEIGHT,
                                         stream + prim, 100ul, &produced) ==
              V9X_STATUS_OK);
        CHECK(decode(stream, prim + produced, &limits) != V9X_I9XX_P5_OK);
    }
}

static void plain_copy(struct v9x_i9xx_copy *copy)
{
    memset(copy, 0, sizeof(*copy));
    CHECK(v9x_i9xx_band_init(&copy->band, WIDTH, HEIGHT, 1024ul) ==
          V9X_STATUS_OK);
}

static void test_copy(void)
{
    struct v9x_i9xx_copy copy;
    v9x_u32 source[16];
    v9x_u32 pairs[4];
    v9x_u32 target[24];
    v9x_u32 n;

    for (n = 0ul; n < 16ul; ++n) {
        source[n] = 0ul;
    }
    source[0] = 0x43200000ul;       /* 160 */
    source[1] = 0xc2f00000ul;       /* -120, inside the band */
    source[2] = HALF;
    source[3] = ONE;
    source[4] = 0x11223344ul;
    source[5] = 0x80aabbccul;
    source[6] = 0xbf800000ul;
    source[7] = 0x40000000ul;
    for (n = 0ul; n < 8ul; ++n) {
        source[8ul + n] = source[n];
    }
    source[8ul + 4ul] = 0x55667788ul;
    pairs[0] = HALF;
    pairs[1] = ONE;
    pairs[2] = INFINITE;
    pairs[3] = NOT_A_NUM;

    /* Five dwords, six, seven, eight and ten, in the chip's order. */
    plain_copy(&copy);
    target[5] = 0xeeeeeeeeul;
    target[10] = 0xeeeeeeeeul;
    CHECK(v9x_i9xx_copy_dwords(&copy) == 5ul);
    CHECK(v9x_i9xx_copy_vertices(&copy, source, 2ul, target) ==
          V9X_I9XX_COPY_OK);
    CHECK(target[0] == source[0] && target[1] == source[1] &&
          target[2] == HALF && target[3] == ONE &&
          target[4] == 0x11223344ul && target[5] == source[0] &&
          target[9] == 0x55667788ul && target[10] == 0xeeeeeeeeul);
    copy.specular = 1ul;
    CHECK(v9x_i9xx_copy_dwords(&copy) == 6ul);
    CHECK(v9x_i9xx_copy_vertices(&copy, source, 1ul, target) ==
          V9X_I9XX_COPY_OK);
    CHECK(target[5] == 0x80aabbccul);
    copy.specular_or = 0xff000000ul;
    copy.textured = 1ul;
    CHECK(v9x_i9xx_copy_dwords(&copy) == 8ul);
    CHECK(v9x_i9xx_copy_vertices(&copy, source, 1ul, target) ==
          V9X_I9XX_COPY_OK);
    CHECK(target[5] == 0xffaabbccul && target[6] == 0xbf800000ul &&
          target[7] == 0x40000000ul);
    copy.pairs = pairs;
    CHECK(v9x_i9xx_copy_dwords(&copy) == 10ul);
    CHECK(v9x_i9xx_copy_vertices(&copy, source, 2ul, target) ==
          V9X_I9XX_COPY_OK);
    CHECK(target[8] == HALF && target[9] == ONE && target[18] == 0ul &&
          target[19] == 0ul);
    CHECK(copy.uv_zeroed == 2ul && copy.z_edged == 0ul);
    copy.specular = 0ul;
    CHECK(v9x_i9xx_copy_dwords(&copy) == 9ul);

    /* The move onto pixel centres. */
    plain_copy(&copy);
    copy.centre = 0.5f;
    CHECK(v9x_i9xx_copy_vertices(&copy, source, 1ul, target) ==
          V9X_I9XX_COPY_OK);
    CHECK(target[0] == 0x43208000ul && target[1] == 0xc2ef0000ul);

    /* Each rule, on the second vertex so the first is not what stops it. */
    {
        static const struct {
            v9x_u32 word;
            v9x_u32 bits;
            v9x_u16 want;
        } rows[] = {
            { 0u, 0x44c00000ul, V9X_I9XX_COPY_OK },     /* 1536, the edge */
            { 0u, 0x44c00001ul, V9X_I9XX_COPY_BAND },
            { 0u, 0xc4800000ul, V9X_I9XX_COPY_OK },     /* -1024 */
            { 0u, 0xc4800001ul, V9X_I9XX_COPY_BAND },
            { 1u, 0x44b00000ul, V9X_I9XX_COPY_OK },     /* 1408 */
            { 1u, 0x44b00001ul, V9X_I9XX_COPY_BAND },
            { 0u, INFINITE, V9X_I9XX_COPY_BAND },
            { 0u, 0xff800000ul, V9X_I9XX_COPY_BAND },
            { 1u, NOT_A_NUM, V9X_I9XX_COPY_BAND },
            { 1u, 0xffc00000ul, V9X_I9XX_COPY_BAND },
            { 2u, ONE, V9X_I9XX_COPY_OK },
            { 2u, 0x3f800080ul, V9X_I9XX_COPY_OK },     /* a step past */
            { 2u, 0x3f800081ul, V9X_I9XX_COPY_Z },
            { 2u, 0x80000000ul, V9X_I9XX_COPY_OK },
            { 2u, 0xb7800000ul, V9X_I9XX_COPY_OK },
            { 2u, 0xb7800001ul, V9X_I9XX_COPY_Z },
            { 2u, NOT_A_NUM, V9X_I9XX_COPY_Z },
            { 3u, 0ul, V9X_I9XX_COPY_RHW },
            { 3u, 0x80000000ul, V9X_I9XX_COPY_RHW },
            { 3u, 0xbf800000ul, V9X_I9XX_COPY_RHW },
            { 3u, 1ul, V9X_I9XX_COPY_OK },
            { 3u, 0x7f7ffffful, V9X_I9XX_COPY_OK },
            { 3u, INFINITE, V9X_I9XX_COPY_RHW },
            { 3u, NOT_A_NUM, V9X_I9XX_COPY_RHW }
        };

        for (n = 0ul; n < sizeof(rows) / sizeof(rows[0]); ++n) {
            v9x_u32 saved = source[8ul + rows[n].word];
            v9x_u32 z;
            v9x_u16 rules;

            source[8ul + rows[n].word] = rows[n].bits;
            plain_copy(&copy);
            CHECK(v9x_i9xx_copy_vertices(&copy, source, 2ul, target) ==
                  rows[n].want);
            /* The run builders' predicates say the same. */
            z = v9x_i9xx_float_depth_edge(source[10]);
            rules = v9x_i9xx_band_holds(&copy.band, source[8], source[9]) ==
                        V9X_FALSE ? V9X_I9XX_COPY_BAND
                  : v9x_i9xx_float_in_range(z, ONE) == V9X_FALSE
                        ? V9X_I9XX_COPY_Z
                  : v9x_i9xx_float_positive_finite(source[11]) == V9X_FALSE
                        ? V9X_I9XX_COPY_RHW : V9X_I9XX_COPY_OK;
            CHECK(rules == rows[n].want);
            if (rows[n].want == V9X_I9XX_COPY_OK) {
                CHECK(target[7] == z);
                CHECK(copy.z_edged == (z != source[10] ? 1ul : 0ul));
            }
            source[8ul + rows[n].word] = saved;
        }
    }
}

/* Strips and fans, with indices and without: every triangle against the
 * winding the core's walker gives it. */
static void test_forms(void)
{
    static const v9x_u16 named[8] = { 40u, 7u, 21u, 3u, 90u, 55u, 12u, 60u };
    v9x_u32 stream[32];
    v9x_u32 written = 0ul;
    v9x_u32 form;
    v9x_u32 indexed;
    v9x_u32 first;
    v9x_u32 n;
    v9x_u32 k;

    for (form = V9X_I9XX_VBUF_STRIP; form <= V9X_I9XX_VBUF_FAN; ++form) {
        for (indexed = 0ul; indexed < 2ul; ++indexed) {
            for (first = 0ul; first < 3ul; ++first) {
                v9x_u32 rebase = indexed != 0ul ? 3ul : 0ul;

                CHECK(v9x_i9xx_build_indexed(indexed != 0ul ? named : 0,
                                             first, 4ul, form, rebase,
                                             stream, 32ul, &written) ==
                      V9X_STATUS_OK);
                CHECK(written == 7ul && stream[0] == (0x7f820000ul | 12ul));
                for (n = 0ul; n < 4ul; ++n) {
                    v9x_u32 at = first + n;
                    v9x_u32 want[3];

                    want[0] = form == V9X_I9XX_VBUF_FAN ? at + 1ul : at;
                    want[1] = form == V9X_I9XX_VBUF_FAN ||
                              (at & 1ul) != 0ul ? at + 2ul : at + 1ul;
                    want[2] = form == V9X_I9XX_VBUF_FAN ? 0ul
                            : (at & 1ul) != 0ul ? at + 1ul : at + 2ul;
                    for (k = 0ul; k < 3ul; ++k) {
                        v9x_u32 corner = 3ul * n + k;
                        v9x_u32 got = (stream[1ul + corner / 2ul] >>
                                       ((corner & 1ul) * 16ul)) & 0xfffful;

                        CHECK(got == (indexed != 0ul
                                          ? named[want[k]] - rebase
                                          : want[k]));
                    }
                }
            }
        }
    }
    /* A list in order; the last corner 16 bits name, and one past it. */
    CHECK(v9x_i9xx_build_indexed(0, 1ul, 1ul, V9X_I9XX_VBUF_LIST, 0ul, stream,
                                 32ul, &written) == V9X_STATUS_OK);
    CHECK(stream[1] == 0x00040003ul && stream[2] == 5ul);
    CHECK(v9x_i9xx_build_indexed(0, 65533ul, 1ul, V9X_I9XX_VBUF_FAN, 0ul,
                                 stream, 32ul, &written) == V9X_STATUS_OK);
    CHECK(v9x_i9xx_build_indexed(0, 65534ul, 1ul, V9X_I9XX_VBUF_FAN, 0ul,
                                 stream, 32ul, &written) != V9X_STATUS_OK);
    CHECK(v9x_i9xx_build_indexed(0, 21845ul, 1ul, V9X_I9XX_VBUF_LIST, 0ul,
                                 stream, 32ul, &written) != V9X_STATUS_OK);
    CHECK(v9x_i9xx_build_indexed(0, 0ul, 1ul, 3ul, 0ul, stream, 32ul,
                                 &written) != V9X_STATUS_OK);
}

/* The quads and types of the core's plan. */
#define QUADS      12ul
#define D3DCOLOR_T 4ul

static v9x_u32 bits_of(float value)
{
    v9x_u32 bits;

    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

/*
 * The re-laying copy against the inline path: the core's own wide vertex
 * (its defaults, and its colours as floats) through the run builder gives
 * the dwords the copy must write.
 */
static void test_shader_copy(void)
{
    static const float colours[8] = {
        -0.25f, 0.0f, 0.1f, 0.4999f, 0.5f, 0.73f, 1.0f, 1.5f
    };
    struct v9x_i9xx_shader_copy copy;
    v9x_u32 offset[QUADS];
    v9x_u32 type[QUADS];
    v9x_u32 source[3ul * 64ul];
    v9x_u32 target[3ul * 38ul + 1ul];
    v9x_u32 inline_run[1ul + 3ul * 38ul];
    float wide[3][48];
    v9x_u32 round;
    v9x_u32 quad;
    v9x_u32 v;
    v9x_u32 k;
    v9x_u32 written = 0ul;
    v9x_u32 random = 7ul;

    v9x_i9xx_vertex_set_band(1024ul);
    for (round = 0ul; round < 2000ul; ++round) {
        v9x_u32 at = 4ul;
        v9x_u32 stride;
        v9x_u32 sets;

        memset(&copy, 0, sizeof(copy));
        CHECK(v9x_i9xx_band_init(&copy.band, WIDTH, HEIGHT, 1024ul) ==
              V9X_STATUS_OK);
        copy.offset = offset;
        copy.type = type;
        copy.loaded = 1ul;
        for (quad = 0ul; quad < QUADS; ++quad) {
            offset[quad] = 0ul;
            type[quad] = 17ul;
            random = random * 1103515245ul + 12345ul;
            if (quad == 0ul) {
                type[quad] = 3ul;
            } else if (((random >> 16) & 3ul) != 0ul) {
                copy.loaded |= 1ul << quad;
                type[quad] = quad == 11ul ? 0ul
                           : (random >> 18) % (quad <= 2ul ? 5ul : 4ul);
                offset[quad] = at * 4ul;
                at += type[quad] == D3DCOLOR_T ? 1ul : type[quad] + 1ul;
            }
        }
        stride = at + (round & 1ul);
        copy.stride = stride * 4ul;
        sets = (random >> 21) % 9ul;
        copy.sets = sets;
        copy.fog_set = sets == 0ul || (random & 0x01000000ul) != 0ul
                           ? V9X_I9XX_COPY_NO_FOG : (random >> 25) % sets;
        CHECK(v9x_i9xx_shader_copy_takes(&copy) == V9X_TRUE);

        for (v = 0ul; v < 3ul; ++v) {
            v9x_u32 *vertex = &source[v * stride];
            float fog = 1.0f;

            for (k = 0ul; k < 48ul; ++k) {
                wide[v][k] = 0.0f;
            }
            wide[v][0] = 10.0f + 100.0f * (float)v;
            wide[v][1] = -30.0f + 7.0f * (float)v;
            wide[v][2] = 0.25f * (float)v;
            wide[v][3] = 0.5f + (float)v;
            for (k = 0ul; k < 4ul; ++k) {
                vertex[k] = bits_of(wide[v][k]);
                wide[v][4ul + k] = 1.0f;
            }
            for (quad = 2ul; quad < 11ul; ++quad) {
                wide[v][4ul * quad + 3ul] = 1.0f;
            }
            for (quad = 1ul; quad < QUADS; ++quad) {
                v9x_u32 *to = &vertex[offset[quad] / 4ul];

                if ((copy.loaded & (1ul << quad)) == 0ul) {
                    continue;
                }
                if (type[quad] == D3DCOLOR_T) {
                    random = random * 1103515245ul + 12345ul;
                    *to = random ^ (random << 13);
                    wide[v][4ul * quad] =
                        (float)((*to >> 16) & 0xfful) / 255.0f;
                    wide[v][4ul * quad + 1ul] =
                        (float)((*to >> 8) & 0xfful) / 255.0f;
                    wide[v][4ul * quad + 2ul] = (float)(*to & 0xfful) / 255.0f;
                    wide[v][4ul * quad + 3ul] = (float)(*to >> 24) / 255.0f;
                    continue;
                }
                /* Short of floats: 0, 0 and 1 make up the rest. */
                for (k = 0ul; k < 4ul; ++k) {
                    float value = quad <= 2ul
                        ? colours[(round + 3ul * v + 5ul * quad + k) & 7ul]
                        : 0.3f * (float)k - 1.7f * (float)quad + (float)v;

                    if (k <= type[quad]) {
                        to[k] = bits_of(value);
                        wide[v][4ul * quad + k] = value;
                    } else {
                        wide[v][4ul * quad + k] = k == 3ul ? 1.0f : 0.0f;
                    }
                }
            }
            /* The factor: its element, else the specular's alpha. */
            fog = (copy.loaded & (1ul << 11)) != 0ul ? wide[v][44]
                                                     : wide[v][11];
            if (copy.fog_set != V9X_I9XX_COPY_NO_FOG) {
                wide[v][12ul + 4ul * copy.fog_set] = fog;
                wide[v][13ul + 4ul * copy.fog_set] = 0.0f;
                wide[v][14ul + 4ul * copy.fog_set] = 0.0f;
                wide[v][15ul + 4ul * copy.fog_set] = 1.0f;
            }
        }
        CHECK(v9x_i9xx_build_shader_run_wide(&wide[0][0], 48ul, 1ul, sets,
                                             WIDTH, HEIGHT, inline_run,
                                             1ul + 3ul * 38ul, &written) ==
              V9X_STATUS_OK);
        k = 3ul * V9X_I9XX_COPY_SHADER_DWORDS(sets);
        CHECK(written == k + 1ul);
        target[k] = 0xeeeeeeeeul;
        CHECK(v9x_i9xx_copy_shader_vertices(&copy, (const v9x_u8 *)source,
                                            3ul, target) == V9X_I9XX_COPY_OK);
        CHECK(target[k] == 0xeeeeeeeeul);
        if (memcmp(target, inline_run + 1, k * 4ul) != 0) {
            printf("FAIL shader copy round %lu differs from the inline run\n",
                   (unsigned long)round);
            ++failures;
            break;
        }
    }
    v9x_i9xx_vertex_set_band(0ul);
}

/* The rules, the points a cut leaves, and the plans it cannot read. */
static void test_shader_copy_rules(void)
{
    static const struct {
        v9x_u32 word;
        v9x_u32 bits;
        v9x_u16 want;           /* before a cut; after one, a point */
    } rows[] = {
        { 0u, 0x44c00000ul, V9X_I9XX_COPY_OK },
        { 0u, 0x44c00001ul, V9X_I9XX_COPY_BAND },
        { 1u, 0xc4800001ul, V9X_I9XX_COPY_BAND },
        { 1u, NOT_A_NUM, V9X_I9XX_COPY_BAND },
        { 2u, 0x3f800080ul, V9X_I9XX_COPY_OK },
        { 2u, 0x40000000ul, V9X_I9XX_COPY_Z },
        { 2u, 0xbf000000ul, V9X_I9XX_COPY_Z },
        { 2u, NOT_A_NUM, V9X_I9XX_COPY_Z },
        { 3u, 0ul, V9X_I9XX_COPY_RHW },
        { 3u, 0xbf800000ul, V9X_I9XX_COPY_RHW },
        { 3u, INFINITE, V9X_I9XX_COPY_RHW }
    };
    /* Vertex 1 is the row's; 2 is a cut's own, past the two of source. */
    static const v9x_u16 names[] = { 0u, 0u, 2u, 0u, 1u, 0u };
    struct v9x_i9xx_shader_copy copy;
    v9x_u32 offset[QUADS];
    v9x_u32 type[QUADS];
    v9x_u32 source[14];
    v9x_u32 target[20];
    v9x_u32 n;
    v9x_u32 k;

    memset(&copy, 0, sizeof(copy));
    memset(offset, 0, sizeof(offset));
    memset(type, 0, sizeof(type));
    CHECK(v9x_i9xx_band_init(&copy.band, WIDTH, HEIGHT, 1024ul) ==
          V9X_STATUS_OK);
    copy.offset = offset;
    copy.type = type;
    copy.loaded = 9ul;                  /* position and set 0 */
    type[0] = 3ul;
    offset[3] = 16ul;
    type[3] = 1ul;
    copy.stride = 28ul;
    copy.sets = 1ul;
    copy.fog_set = V9X_I9XX_COPY_NO_FOG;
    CHECK(v9x_i9xx_shader_copy_takes(&copy) == V9X_TRUE);
    memset(source, 0, sizeof(source));
    source[0] = 0x43200000ul;
    source[1] = 0x42f00000ul;
    source[2] = HALF;
    source[3] = ONE;
    source[4] = NOT_A_NUM;
    source[5] = 0xbf800000ul;
    memcpy(source + 7, source, 7u * sizeof(source[0]));

    for (n = 0ul; n < sizeof(rows) / sizeof(rows[0]); ++n) {
        v9x_u32 saved = source[7ul + rows[n].word];

        source[7ul + rows[n].word] = rows[n].bits;
        copy.cut = 0ul;
        CHECK(v9x_i9xx_copy_shader_vertices(&copy, (const v9x_u8 *)source,
                                            2ul, target) == rows[n].want);
        copy.cut = 1ul;
        copy.unnamed = 0ul;
        CHECK(v9x_i9xx_copy_shader_vertices(&copy, (const v9x_u8 *)source,
                                            2ul, target) == V9X_I9XX_COPY_OK);
        CHECK(copy.unnamed == (rows[n].want != V9X_I9XX_COPY_OK));
        CHECK(v9x_i9xx_shader_list_sound(&copy, (const v9x_u8 *)source, 2ul,
                                         names, 4ul) == V9X_TRUE);
        CHECK(v9x_i9xx_shader_list_sound(&copy, (const v9x_u8 *)source, 2ul,
                                         names, 6ul) ==
              (rows[n].want == V9X_I9XX_COPY_OK ? V9X_TRUE : V9X_FALSE));
        if (rows[n].want != V9X_I9XX_COPY_OK) {
            for (k = 0ul; k < 10ul; ++k) {
                CHECK(target[10ul + k] == (k == 3ul ? ONE : 0ul));
            }
        }
        source[7ul + rows[n].word] = saved;
    }
    /* A coordinate that is no number, as 0 and counted; the centre. */
    copy.cut = 0ul;
    copy.uv_zeroed = 0ul;
    copy.centre = 0.5f;
    CHECK(v9x_i9xx_copy_shader_vertices(&copy, (const v9x_u8 *)source, 1ul,
                                        target) == V9X_I9XX_COPY_OK);
    CHECK(copy.uv_zeroed == 1ul && target[6] == 0ul &&
          target[7] == 0xbf800000ul && target[8] == 0ul && target[9] == ONE);
    CHECK(target[0] == 0x43208000ul && target[1] == 0x42f10000ul);
    CHECK(target[4] == 0xfffffffful && target[5] == 0xff000000ul);

    /* Not plans it reads. */
    copy.stride = 20ul;
    CHECK(v9x_i9xx_shader_copy_takes(&copy) == V9X_FALSE);
    copy.stride = 26ul;
    CHECK(v9x_i9xx_shader_copy_takes(&copy) == V9X_FALSE);
    copy.stride = 28ul;
    type[3] = D3DCOLOR_T;
    CHECK(v9x_i9xx_shader_copy_takes(&copy) == V9X_FALSE);
    type[3] = 5ul;
    CHECK(v9x_i9xx_shader_copy_takes(&copy) == V9X_FALSE);
    type[3] = 1ul;
    offset[3] = 18ul;
    CHECK(v9x_i9xx_shader_copy_takes(&copy) == V9X_FALSE);
    offset[3] = 0xfffffff8ul;
    CHECK(v9x_i9xx_shader_copy_takes(&copy) == V9X_FALSE);
    offset[3] = 16ul;
    copy.sets = 9ul;
    CHECK(v9x_i9xx_shader_copy_takes(&copy) == V9X_FALSE);
    copy.sets = 1ul;
    copy.fog_set = 1ul;
    CHECK(v9x_i9xx_shader_copy_takes(&copy) == V9X_FALSE);
    copy.fog_set = 0ul;
    CHECK(v9x_i9xx_shader_copy_takes(&copy) == V9X_TRUE);
    type[0] = 2ul;
    CHECK(v9x_i9xx_shader_copy_takes(&copy) == V9X_FALSE);
    type[0] = 3ul;
    copy.loaded = 8ul;
    CHECK(v9x_i9xx_shader_copy_takes(&copy) == V9X_FALSE);
}

/*
 * A shader's stream drawing from the buffer: the shader decoder with the
 * buffer declared, its pitch the shader vertex's for each set count.
 */
static void test_shader_decoder(void)
{
    static const v9x_u16 list[6] = { 0u, 1u, 2u, 2u, 1u, 3u };
    struct v9x_i9xx_texture maps[V9X_I9XX_SHADER_STAGES];
    struct v9x_i9xx_decode_shader shader;
    struct v9x_i9xx_decode_limits limits;
    v9x_u32 stream[400];
    v9x_u32 sets;
    v9x_u32 rejected = 0ul;

    memset(maps, 0, sizeof(maps));
    for (sets = 0ul; sets <= 8ul; ++sets) {
        v9x_u32 dwords = V9X_I9XX_COPY_SHADER_DWORDS(sets);
        v9x_u32 at = 0ul;
        v9x_u32 load;
        v9x_u32 prim;
        v9x_u32 saved;
        v9x_u32 produced = 0ul;

        memset(&shader, 0, sizeof(shader));
        shader.sets = sets;
        v9x_i9xx_decode_limits_clear(&limits);
        limits.target_offset = TARGET;
        limits.target_bytes = PITCH * HEIGHT;
        limits.target_pitch = PITCH;
        limits.target_width = WIDTH;
        limits.target_height = HEIGHT;
        limits.kind = V9X_I9XX_SCENE_RUNTIME;
        limits.guard_band = 1024ul;
        limits.vertex_base = BUFFER;
        limits.vertex_bytes = 4ul * dwords * 4ul;
        limits.vertex_count = 4ul;
        stream[at++] = V9X_I9XX_MI_FLUSH_READ;
        CHECK(v9x_i9xx_build_shader_state(
                  TARGET, PITCH, WIDTH, HEIGHT, maps, 0ul, 0ul, sets, 0ul,
                  0ul, 0ul, V9X_I9XX_COMPAREFUNC_LESS, 0ul, 0ul, 0ul,
                  stream + at, 300ul, &produced) == V9X_STATUS_OK);
        at += produced;
        CHECK(v9x_i9xx_build_fragment_program(stream + at, 100ul,
                                              &produced) == V9X_STATUS_OK);
        at += produced;
        load = at;
        CHECK(v9x_i9xx_build_vertex_buffer(BUFFER, dwords, stream + at, 16ul,
                                           &produced) == V9X_STATUS_OK);
        at += produced;
        prim = at;
        CHECK(v9x_i9xx_build_indexed(list, 0ul, 2ul, V9X_I9XX_VBUF_LIST, 0ul,
                                     stream + at, 16ul, &produced) ==
              V9X_STATUS_OK);
        at += produced;
        stream[at++] = V9X_I9XX_MI_FLUSH;
#define DECODE_SHADER() v9x_i9xx_decode_shader_stream( \
            stream, at, &limits, &shader, &rejected)
        CHECK(DECODE_SHADER() == V9X_I9XX_P5_OK);
        limits.vertex_bytes -= 4ul;
        CHECK(DECODE_SHADER() == V9X_I9XX_P5_VERTEX_RANGE);
        limits.vertex_bytes += 4ul;
        saved = stream[load + 2ul];
        stream[load + 2ul] += 0x01010000ul;
        CHECK(DECODE_SHADER() == V9X_I9XX_P5_VERTEX_FORMAT);
        stream[load + 2ul] = saved;
        saved = stream[prim + 2ul];
        stream[prim + 2ul] = (saved & 0xfffful) | 0x00040000ul;
        CHECK(DECODE_SHADER() == V9X_I9XX_P5_VERTEX_RANGE);
        stream[prim + 2ul] = saved;
        limits.vertex_count = 0ul;
        CHECK(DECODE_SHADER() != V9X_I9XX_P5_OK);
        limits.vertex_count = 4ul;
        CHECK(DECODE_SHADER() == V9X_I9XX_P5_OK);
    }
}

/* Constants, so the compiler is the test. */
typedef char v9x_assert_i9xx_arena_sizes[
    (V9X_I9XX_ARENA_POOL_BYTES == V9X_I9XX_POOL_BYTES &&
     V9X_I9XX_POOL_HEAP_BYTES(32ul * MIB) == 31ul * MIB &&
     V9X_I9XX_POOL_HEAP_BYTES(16ul * MIB) == 16ul * MIB &&
     V9X_I9XX_POOL_HEAP_BYTES(0ul) == 0ul) ? 1 : -1];

static void test_arena_place(void)
{
    v9x_u32 offset = 99ul;
    v9x_u32 bytes = 99ul;

    /* The netbook: 8 MiB stolen, the pool after it. */
    CHECK(v9x_i9xx_arena_place(8ul * MIB, 31ul * MIB, &offset, &bytes) ==
          V9X_TRUE);
    CHECK(offset == 39ul * MIB && bytes == MIB);
    /* The three smaller pools, and one published whole by an older
     * display driver. */
    CHECK(v9x_i9xx_arena_place(8ul * MIB, 32ul * MIB, &offset, &bytes) ==
          V9X_FALSE);
    CHECK(offset == 0ul && bytes == 0ul);
    CHECK(v9x_i9xx_arena_place(8ul * MIB, 16ul * MIB, &offset, &bytes) ==
          V9X_FALSE);
    CHECK(v9x_i9xx_arena_place(8ul * MIB, 8ul * MIB, &offset, &bytes) ==
          V9X_FALSE);
    CHECK(v9x_i9xx_arena_place(0ul, 0ul, &offset, &bytes) == V9X_FALSE);
    /* 31 MiB because the mapping ended there: no arena behind it. */
    CHECK(v9x_i9xx_arena_place(33ul * MIB, 31ul * MIB, &offset, &bytes) ==
          V9X_FALSE);
    CHECK(v9x_i9xx_arena_place(32ul * MIB, 31ul * MIB, &offset, &bytes) ==
          V9X_TRUE);
}

static void test_arena(void)
{
    static struct v9x_i9xx_arena arena;
    v9x_u32 offset = 0ul;
    v9x_u32 wait = 0ul;
    v9x_u32 n;
    const v9x_u32 base = 39ul * MIB;
    /* What a caller may use: 64 KiB less the tail kept back. */
    const v9x_u32 room = 0x10000ul - V9X_I9XX_ARENA_TAIL_BYTES;

    /* None at all. */
    v9x_i9xx_arena_init(&arena, 0ul, 0ul);
    CHECK(v9x_i9xx_arena_reserve(&arena, 0ul, 64ul, &offset, &wait) !=
          V9X_STATUS_OK);
    CHECK(wait == 0ul);

    v9x_i9xx_arena_init(&arena, base, 0x10000ul);
    CHECK(v9x_i9xx_arena_reserve(&arena, 0ul, 0ul, &offset, &wait) !=
          V9X_STATUS_OK);
    CHECK(wait == 0ul);
    CHECK(v9x_i9xx_arena_reserve(&arena, 0ul, room + 1ul, &offset, &wait) !=
          V9X_STATUS_OK);
    CHECK(wait == 0ul);
    /* Reserved and dropped: the same place again. */
    CHECK(v9x_i9xx_arena_reserve(&arena, 0ul, 100ul, &offset, &wait) ==
          V9X_STATUS_OK);
    CHECK(offset == base);
    CHECK(v9x_i9xx_arena_reserve(&arena, 0ul, 100ul, &offset, &wait) ==
          V9X_STATUS_OK);
    CHECK(offset == base);
    v9x_i9xx_arena_commit(&arena, 10ul);
    /* The next starts on its own line. */
    CHECK(v9x_i9xx_arena_reserve(&arena, 0ul, 0x7000ul, &offset, &wait) ==
          V9X_STATUS_OK);
    CHECK(offset == base + 128ul);
    v9x_i9xx_arena_commit(&arena, 11ul);
    CHECK(v9x_i9xx_arena_reserve(&arena, 9ul, 0x7000ul, &offset, &wait) ==
          V9X_STATUS_OK);
    CHECK(offset == base + 128ul + 0x7000ul);
    v9x_i9xx_arena_commit(&arena, 12ul);

    /* Full: nothing at the end, and the front is still being read. */
    CHECK(v9x_i9xx_arena_reserve(&arena, 9ul, 0x4000ul, &offset, &wait) ==
          V9X_STATUS_INSUFFICIENT_MEMORY);
    CHECK(wait == 10ul);
    /* The first region alone is too small; the second must land. */
    CHECK(v9x_i9xx_arena_reserve(&arena, 10ul, 0x4000ul, &offset, &wait) ==
          V9X_STATUS_INSUFFICIENT_MEMORY);
    CHECK(wait == 11ul);
    /* It has: wrapped to the front, up to the third and not into it. */
    CHECK(v9x_i9xx_arena_reserve(&arena, 11ul, 0x4000ul, &offset, &wait) ==
          V9X_STATUS_OK);
    CHECK(offset == base);
    v9x_i9xx_arena_commit(&arena, 13ul);
    CHECK(v9x_i9xx_arena_reserve(&arena, 11ul, 0x3080ul, &offset, &wait) ==
          V9X_STATUS_OK);
    CHECK(offset == base + 0x4000ul);
    v9x_i9xx_arena_commit(&arena, 14ul);
    /* Exactly full: the newest ends where the oldest starts, which must
     * not read as empty. */
    CHECK(v9x_i9xx_arena_reserve(&arena, 11ul, 64ul, &offset, &wait) ==
          V9X_STATUS_INSUFFICIENT_MEMORY);
    CHECK(wait == 12ul);
    /* Everything done: the whole arena again. */
    CHECK(v9x_i9xx_arena_reserve(&arena, 14ul, room, &offset, &wait) ==
          V9X_STATUS_OK);
    CHECK(offset == base);
    v9x_i9xx_arena_commit(&arena, 15ul);

    /* The sequence wraps past zero, which is never issued: 1 is after
     * FFFFFFFFh, and a stored FFFFFFFEh has not reached either. */
    v9x_i9xx_arena_init(&arena, base, 0x10000ul);
    CHECK(v9x_i9xx_arena_reserve(&arena, 0xfffffff0ul, 0x8000ul, &offset,
                                 &wait) == V9X_STATUS_OK);
    v9x_i9xx_arena_commit(&arena, 0xfffffffful);
    CHECK(v9x_i9xx_arena_reserve(&arena, 0xfffffff0ul, 0x7000ul, &offset,
                                 &wait) == V9X_STATUS_OK);
    v9x_i9xx_arena_commit(&arena, 1ul);
    CHECK(v9x_i9xx_arena_reserve(&arena, 0xfffffffeul, 0x8000ul, &offset,
                                 &wait) == V9X_STATUS_INSUFFICIENT_MEMORY);
    CHECK(wait == 0xfffffffful);
    CHECK(v9x_i9xx_arena_reserve(&arena, 0xfffffffful, 0x8000ul, &offset,
                                 &wait) == V9X_STATUS_OK);
    CHECK(offset == base);
    CHECK(v9x_i9xx_arena_reserve(&arena, 1ul, room, &offset, &wait) ==
          V9X_STATUS_OK);

    /* More regions than the table holds wait for the oldest, however much
     * room is left. */
    v9x_i9xx_arena_init(&arena, base, MIB);
    for (n = 0ul; n < V9X_I9XX_ARENA_REGIONS; ++n) {
        CHECK(v9x_i9xx_arena_reserve(&arena, 0ul, 64ul, &offset, &wait) ==
              V9X_STATUS_OK);
        v9x_i9xx_arena_commit(&arena, n + 1ul);
    }
    CHECK(v9x_i9xx_arena_reserve(&arena, 0ul, 64ul, &offset, &wait) ==
          V9X_STATUS_INSUFFICIENT_MEMORY);
    CHECK(wait == 1ul);
    CHECK(v9x_i9xx_arena_reserve(&arena, 1ul, 64ul, &offset, &wait) ==
          V9X_STATUS_OK);
}

/*
 * A long run against a model: no region handed out overlaps one whose
 * sequence has not been stored, and none leaves the arena.
 */
static void test_arena_run(void)
{
    static struct v9x_i9xx_arena arena;
    static struct {
        v9x_u32 start;
        v9x_u32 end;
        v9x_u32 sequence;
    } live[256];
    v9x_u32 sequence = 0xffffff00ul;
    v9x_u32 stored = 0xffffff00ul;
    v9x_u32 random = 12345ul;
    v9x_u32 count = 0ul;
    v9x_u32 round;
    v9x_u32 n;
    v9x_u32 overlaps = 0ul;
    v9x_u32 stuck = 0ul;
    const v9x_u32 base = 39ul * MIB;

    v9x_i9xx_arena_init(&arena, base, 0x20000ul);
    for (round = 0ul; round < 20000ul; ++round) {
        v9x_u32 offset = 0ul;
        v9x_u32 wait = 0ul;
        v9x_u32 bytes;
        v9x_u32 kept = 0ul;

        random = random * 1103515245ul + 12345ul;
        bytes = 1ul + ((random >> 8) % 0x9000ul);
        while (v9x_i9xx_arena_reserve(&arena, stored, bytes, &offset,
                                      &wait) != V9X_STATUS_OK) {
            if (wait == 0ul ||
                v9x_i9xx_sequence_reached(stored, wait) != V9X_FALSE) {
                ++stuck;
                break;
            }
            stored = wait;
        }
        for (n = 0ul; n < count; ++n) {
            if (v9x_i9xx_sequence_reached(stored, live[n].sequence) !=
                V9X_FALSE) {
                continue;
            }
            live[kept++] = live[n];
        }
        count = kept;
        for (n = 0ul; n < count; ++n) {
            if (offset < live[n].end && live[n].start < offset + bytes) {
                ++overlaps;
            }
        }
        if (offset < base ||
            offset + bytes > base + 0x20000ul - V9X_I9XX_ARENA_TAIL_BYTES) {
            ++overlaps;
        }
        sequence = v9x_i9xx_sequence_next(sequence);
        v9x_i9xx_arena_commit(&arena, sequence);
        if (count < 256ul) {
            live[count].start = offset;
            live[count].end = offset + bytes;
            live[count].sequence = sequence;
            ++count;
        }
    }
    CHECK(overlaps == 0ul);
    CHECK(stuck == 0ul);
}

/* A busy chip is waited for however long the frame, a stopped one until the
 * limit. */
static void test_wait(void)
{
    struct v9x_i9xx_wait wait;
    v9x_u32 n;

    memset(&wait, 0, sizeof(wait));

    /* Five times the limit, a batch finishing every third call. */
    v9x_i9xx_wait_begin(&wait);
    for (n = 0ul; n < 50ul; ++n) {
        CHECK(v9x_i9xx_wait_stopped(&wait, 0xfffffff8ul + n / 3ul, 10ul,
                                    100ul) == V9X_FALSE);
    }
    CHECK(wait.total == 500ul);

    /* Then it stops: the limit from where it last moved, not from here. */
    for (n = 0ul; n < 40ul; ++n) {
        if (v9x_i9xx_wait_stopped(&wait, 0xfffffff8ul + 16ul, 10ul,
                                  100ul) != V9X_FALSE) {
            break;
        }
    }
    CHECK(n == 8ul);

    /* Another sequence, the chip never having moved. */
    v9x_i9xx_wait_begin(&wait);
    CHECK(wait.total == 0ul);
    for (n = 0ul; n < 40ul; ++n) {
        if (v9x_i9xx_wait_stopped(&wait, 0xfffffff8ul + 16ul, 10ul,
                                  100ul) != V9X_FALSE) {
            break;
        }
    }
    CHECK(n == 9ul && wait.total == 100ul);
}

unsigned int v9x_run_i9xx_vbuf_tests(void)
{
    test_packets();
    test_decoder();
    test_copy();
    test_forms();
    test_shader_copy();
    test_shader_copy_rules();
    test_shader_decoder();
    test_arena_place();
    test_arena();
    test_arena_run();
    test_wait();
    return failures;
}
