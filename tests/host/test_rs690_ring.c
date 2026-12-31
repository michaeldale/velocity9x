#include <stdio.h>
#include <string.h>

#include "velocity9x/rs690_cp_microcode.h"
#include "velocity9x/rs690_ring.h"

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

#define CAPACITY 512u
static v9x_u32 words[CAPACITY];

/* A decoder for the packets the module writes, independent of its encoder:
 * the register writes a CP would make of them. A 3D_DRAW_IMMD_2 reads back
 * as VF_CNTL and port writes. Returns the count, or 0xffffffff for a packet
 * that runs past the end or is of another kind. */
static v9x_u32 decode(const struct v9x_rs690_ring_stream *stream,
                      v9x_u32 *offsets, v9x_u32 *values)
{
    v9x_u32 at = 0u;
    v9x_u32 count = 0u;

    while (at < stream->count) {
        v9x_u32 header = stream->dwords[at++];
        v9x_u32 payload = ((header >> 16) & 0x3ffful) + 1ul;
        v9x_u32 index;

        if (header == 0x80000000ul) {
            continue;
        }
        if (at + payload > stream->count) {
            return 0xfffffffful;
        }
        if ((header >> 30) == 0ul) {
            for (index = 0u; index < payload; ++index) {
                offsets[count] = ((header & 0x1ffful) << 2) + index * 4ul;
                values[count++] = stream->dwords[at++];
            }
        } else if ((header & 0xc000fffful) == 0xc0003500ul) {
            for (index = 0u; index < payload; ++index) {
                offsets[count] = index == 0u ? 0x2084ul : 0x2000ul;
                values[count++] = stream->dwords[at++];
            }
        } else {
            return 0xfffffffful;
        }
    }
    return count;
}

static void check_round_trip(const struct v9x_rs690_3d_list *list)
{
    struct v9x_rs690_ring_stream stream;
    static v9x_u32 offsets[CAPACITY];
    static v9x_u32 values[CAPACITY];
    v9x_u32 count;

    v9x_rs690_ring_stream_begin(&stream, words, CAPACITY);
    v9x_rs690_ring_put_writes(&stream, list->offsets, list->values,
                              list->count);
    CHECK(stream.failed == 0ul);
    count = decode(&stream, offsets, values);
    CHECK(count == list->count);
    if (count == list->count) {
        CHECK(memcmp(offsets, list->offsets,
                     (size_t)count * sizeof(offsets[0])) == 0);
        CHECK(memcmp(values, list->values,
                     (size_t)count * sizeof(values[0])) == 0);
    }
}

/* Everything the test program and the HAL send, through the packets and
 * back: the same writes in the same order. */
static void test_lists_survive(void)
{
    struct v9x_rs690_3d_list list;
    struct v9x_rs690_3d_state state;
    v9x_u32 vertices[12u * 10u];
    v9x_u32 index;

    for (index = 0u; index < 12u * 10u; ++index) {
        vertices[index] = 0x3f800000ul + index;
    }
    CHECK(v9x_rs690_build_3d_init(0ul, 0ul, &list) == V9X_STATUS_OK);
    check_round_trip(&list);

    memset(&state, 0, sizeof(state));
    state.target.fb_gpu_base = 0x78000000ul;
    state.target.fb_bytes = 0x02000000ul;
    state.target.offset = 0x00e00000ul;
    state.target.pitch_bytes = 256ul;
    state.target.bytes_per_pixel = 4ul;
    state.target.width = 64ul;
    state.target.height = 16ul;
    CHECK(v9x_rs690_build_3d_state(&state, &list) == V9X_STATUS_OK);
    check_round_trip(&list);

    CHECK(v9x_rs690_build_3d_draw_tl(V9X_RS690_PRIM_TRIANGLES, vertices,
                                     12ul, &list) == V9X_STATUS_OK);
    check_round_trip(&list);
    CHECK(v9x_rs690_build_3d_draw_tl2(V9X_RS690_PRIM_TRIANGLES, vertices,
                                      12ul, &list) == V9X_STATUS_OK);
    check_round_trip(&list);
    CHECK(v9x_rs690_build_3d_finish(&list) == V9X_STATUS_OK);
    check_round_trip(&list);
}

/* Exact dwords, against r300d.h's PACKET0 and PACKET3 and the X driver's
 * 3D_DRAW_IMMD_2 header (radeon_exa_render.c:2420). */
static void test_packets(void)
{
    static const v9x_u32 offsets[7] = {
        0x4e28ul, 0x4e2cul, 0x4e38ul, 0x2080ul, 0x2084ul, 0x2000ul, 0x2000ul
    };
    static const v9x_u32 values[7] = { 1ul, 2ul, 3ul, 4ul, 5ul, 6ul, 7ul };
    struct v9x_rs690_ring_stream stream;

    v9x_rs690_ring_stream_begin(&stream, words, CAPACITY);
    v9x_rs690_ring_put_writes(&stream, offsets, values, 7ul);
    CHECK(stream.failed == 0ul);
    CHECK(stream.count == 11ul);
    CHECK(words[0] == (0x00010000ul | (0x4e28ul >> 2)));
    CHECK(words[1] == 1ul && words[2] == 2ul);
    CHECK(words[3] == (0x4e38ul >> 2) && words[4] == 3ul);
    /* VAP_CNTL is VF_CNTL's neighbour and must not swallow it. */
    CHECK(words[5] == (0x2080ul >> 2) && words[6] == 4ul);
    CHECK(words[7] == 0xc0023500ul);
    CHECK(words[8] == 5ul && words[9] == 6ul && words[10] == 7ul);

    CHECK(v9x_rs690_ring_draw_header(0ul) == 0ul);
    CHECK(v9x_rs690_ring_draw_header(0x3ffful) == 0xffff3500ul);
    CHECK(v9x_rs690_ring_draw_header(0x4000ul) == 0ul);
}

static void test_refusals(void)
{
    struct v9x_rs690_ring_stream stream;
    v9x_u32 offset = V9X_RS690_SE_PORT_DATA0;
    v9x_u32 value = 0ul;

    /* A vertex with no draw. */
    v9x_rs690_ring_stream_begin(&stream, words, CAPACITY);
    v9x_rs690_ring_put_writes(&stream, &offset, &value, 1ul);
    CHECK(stream.failed != 0ul && stream.count == 0ul);

    /* A draw with no vertices. */
    offset = V9X_RS690_VAP_VF_CNTL;
    v9x_rs690_ring_stream_begin(&stream, words, CAPACITY);
    v9x_rs690_ring_put_writes(&stream, &offset, &value, 1ul);
    CHECK(stream.failed != 0ul && stream.count == 0ul);

    /* A register a PACKET0 cannot name. */
    offset = 0x8000ul;
    v9x_rs690_ring_stream_begin(&stream, words, CAPACITY);
    v9x_rs690_ring_put_writes(&stream, &offset, &value, 1ul);
    CHECK(stream.failed != 0ul && stream.count == 0ul);

    /* Out of room, and it stays failed. */
    v9x_rs690_ring_stream_begin(&stream, words, 3ul);
    v9x_rs690_ring_put_fence(&stream, 1ul);
    CHECK(stream.failed != 0ul && stream.count == 3ul);
    v9x_rs690_ring_put_padding(&stream);
    CHECK(stream.count == 3ul);
}

static void test_fence_and_padding(void)
{
    struct v9x_rs690_ring_stream stream;
    v9x_u32 index;

    v9x_rs690_ring_stream_begin(&stream, words, CAPACITY);
    v9x_rs690_ring_put_padding(&stream);
    CHECK(stream.count == 0ul);
    v9x_rs690_ring_put_sync(&stream);
    CHECK(words[0] == (0x1724ul >> 2) && words[1] == 0x33ul);
    v9x_rs690_ring_put_fence(&stream, 0xdeadbeeful);
    CHECK(words[2] == (0x1714ul >> 2) && words[3] == 5ul);
    CHECK(words[4] == (0x1720ul >> 2) && words[5] == 0x00030000ul);
    CHECK(words[6] == (0x15e0ul >> 2) && words[7] == 0xdeadbeeful);
    v9x_rs690_ring_put_padding(&stream);
    CHECK(stream.count == V9X_RS690_RING_ALIGN_DWORDS);
    for (index = 8u; index < 16u; ++index) {
        CHECK(words[index] == 0x80000000ul);
    }
}

static void test_start_and_stop(void)
{
    struct v9x_rs690_3d_list list;

    CHECK(v9x_rs690_ring_build_start(0x78f00000ul, 131072ul, &list) ==
          V9X_STATUS_OK);
    /* 131,072 dwords are 2^16 quadwords, Linux's order_base_2(size / 8). */
    CHECK(list.offsets[1] == V9X_RS690_CP_RB_CNTL &&
          list.values[1] == 0x08040910ul);
    CHECK(list.offsets[2] == V9X_RS690_CP_RB_BASE &&
          list.values[2] == 0x78f00000ul);
    CHECK(list.offsets[3] == V9X_RS690_CP_RB_CNTL &&
          list.values[3] == 0x88040910ul);
    CHECK(list.offsets[7] == V9X_RS690_CP_RB_CNTL &&
          list.values[7] == 0x08040910ul);
    /* The CP is enabled last. */
    CHECK(list.count == 11ul);
    CHECK(list.offsets[10] == V9X_RS690_CP_CSQ_CNTL_REG &&
          list.values[10] == V9X_RS690_CSQ_PRIBM_INDBM);

    CHECK(v9x_rs690_ring_build_start(0x78f00000ul, 1024ul, &list) ==
          V9X_STATUS_OK && (list.values[1] & 0x3ful) == 9ul);
    CHECK(v9x_rs690_ring_build_start(0x78f00800ul, 1024ul, &list) !=
          V9X_STATUS_OK);
    CHECK(v9x_rs690_ring_build_start(0x78f00000ul, 1000ul, &list) !=
          V9X_STATUS_OK);
    CHECK(v9x_rs690_ring_build_start(0x78f00000ul, 1536ul, &list) !=
          V9X_STATUS_OK);
    CHECK(v9x_rs690_ring_build_start(0x78f00000ul, 524288ul, &list) !=
          V9X_STATUS_OK);

    CHECK(v9x_rs690_ring_build_stop(&list) == V9X_STATUS_OK);
    CHECK(list.count == 3ul);
    CHECK(list.offsets[1] == V9X_RS690_CP_CSQ_CNTL_REG &&
          list.values[1] == 0ul);
}

/* What may be written before the read pointer is met, and that a full ring
 * is never taken for an empty one. */
static void test_free(void)
{
    v9x_u32 write;
    v9x_u32 read;

    CHECK(v9x_rs690_ring_free(0ul, 0ul, 65536ul) == 65520ul);
    CHECK(v9x_rs690_ring_free(1024ul, 1024ul, 65536ul) == 65520ul);
    CHECK(v9x_rs690_ring_free(0ul, 16ul, 65536ul) == 65504ul);
    CHECK(v9x_rs690_ring_free(16ul, 0ul, 65536ul) == 0ul);
    CHECK(v9x_rs690_ring_free(32ul, 0ul, 65536ul) == 16ul);
    CHECK(v9x_rs690_ring_free(16ul, 65520ul, 65536ul) == 16ul);
    for (read = 0ul; read < 1024ul; read += 5ul) {
        for (write = 0ul; write < 1024ul; ++write) {
            v9x_u32 room = v9x_rs690_ring_free(read, write, 1024ul);
            v9x_u32 gap = (read - write) & 1023ul;

            CHECK(room % 16ul == 0ul && room < 1024ul);
            CHECK(gap == 0ul || room < gap);
        }
    }
}

/* The file's first and last bytes, so a byte-order slip in the generator
 * shows. The generator checks the whole file's hash. */
static void test_microcode(void)
{
    CHECK(v9x_rs690_cp_microcode[0] == 0x00000008ul);
    CHECK(v9x_rs690_cp_microcode[1] == 0x000000ddul);
    CHECK(v9x_rs690_cp_microcode[2] == 0x00000008ul);
    CHECK(v9x_rs690_cp_microcode[3] == 0x000000dful);
}

unsigned int v9x_run_rs690_ring_tests(void)
{
    failures = 0u;
    test_lists_survive();
    test_packets();
    test_refusals();
    test_fence_and_padding();
    test_start_and_stop();
    test_free();
    test_microcode();
    return failures;
}
