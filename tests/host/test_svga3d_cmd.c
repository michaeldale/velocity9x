/*
 * The legacy SVGA3D command words (src\chipsets\vm\svga3d_cmd.c) against
 * the layouts in VMware's svga3d_cmd.h: each command's id, its byte count,
 * and where the fields the host acts on land.
 */
#include <stdio.h>
#include <string.h>

#include "velocity9x/svga3d_cmd.h"
#include "velocity9x/svga3d_pool.h"
#include "velocity9x/vm.h"

static unsigned int failures;

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            printf("svga3d_cmd: %s:%d: %s\n", __FILE__, __LINE__, \
                   #condition); \
            ++failures; \
        } \
    } while (0)

#define TEST_WORDS 64u
#define TEST_GUARD 0xa5a5a5a5ul

static v9x_u32 test_words[TEST_WORDS + 1u];

static void test_start(struct v9x_svga3d_stream *stream, v9x_u32 capacity)
{
    unsigned int index;

    for (index = 0u; index <= TEST_WORDS; ++index) {
        test_words[index] = TEST_GUARD;
    }
    v9x_svga3d_begin(stream, test_words, capacity);
}

static void test_surface_and_context(void)
{
    struct v9x_svga3d_stream stream;

    test_start(&stream, TEST_WORDS);
    v9x_svga3d_define_surface(&stream, 7ul,
                              V9X_SVGA3D_SURFACE_HINT_RENDERTARGET,
                              V9X_SVGA3D_A8R8G8B8, 64ul, 32ul);
    CHECK(stream.count == 14ul);
    CHECK(test_words[0] == 1040ul && test_words[1] == 48ul);
    CHECK(test_words[2] == 7ul && test_words[3] == 0x40ul);
    CHECK(test_words[4] == 2ul);
    /* One mip on face 0, none on the other five, then the size. */
    CHECK(test_words[5] == 1ul && test_words[6] == 0ul);
    CHECK(test_words[10] == 0ul);
    CHECK(test_words[11] == 64ul && test_words[12] == 32ul &&
          test_words[13] == 1ul);

    test_start(&stream, TEST_WORDS);
    v9x_svga3d_define_context(&stream, 3ul);
    v9x_svga3d_set_render_target(&stream, 3ul, V9X_SVGA3D_RT_COLOR0, 7ul);
    v9x_svga3d_fence(&stream, 0x1234ul);
    CHECK(test_words[0] == 1045ul && test_words[1] == 4ul &&
          test_words[2] == 3ul);
    CHECK(test_words[3] == 1050ul && test_words[4] == 20ul);
    CHECK(test_words[5] == 3ul && test_words[6] == 2ul &&
          test_words[7] == 7ul);
    CHECK(test_words[8] == 0ul && test_words[9] == 0ul);
    /* The fence is a 2D command: no byte count. */
    CHECK(test_words[10] == 30ul && test_words[11] == 0x1234ul);
    CHECK(stream.count == 12ul && stream.overflow == V9X_FALSE);
}

static void test_clear_and_dma(void)
{
    struct v9x_svga3d_stream stream;
    struct v9x_svga3d_dma dma;

    test_start(&stream, TEST_WORDS);
    v9x_svga3d_clear(&stream, 3ul, V9X_SVGA3D_CLEAR_COLOR, 0xff204060ul,
                     0x3f800000ul, 64ul, 32ul);
    CHECK(stream.count == 11ul);
    CHECK(test_words[0] == 1057ul && test_words[1] == 36ul);
    CHECK(test_words[3] == 1ul && test_words[4] == 0xff204060ul);
    CHECK(test_words[5] == 0x3f800000ul && test_words[6] == 0ul);
    CHECK(test_words[9] == 64ul && test_words[10] == 32ul);

    dma.sid = 7ul;
    dma.transfer = V9X_SVGA3D_READ_HOST_VRAM;
    dma.guest_offset = 0x00800000ul;
    dma.guest_pitch = 256ul;
    dma.guest_bytes = 8192ul;
    dma.width = 64ul;
    dma.height = 32ul;
    test_start(&stream, TEST_WORDS);
    v9x_svga3d_surface_dma(&stream, &dma);
    CHECK(stream.count == 21ul);
    CHECK(test_words[0] == 1044ul && test_words[1] == 76ul);
    CHECK(test_words[2] == 0xfffffffeul && test_words[3] == 0x00800000ul);
    CHECK(test_words[4] == 256ul && test_words[5] == 7ul);
    CHECK(test_words[8] == 2ul);
    CHECK(test_words[12] == 64ul && test_words[13] == 32ul &&
          test_words[14] == 1ul);
    /* The suffix: 12 bytes, its own size word included. */
    CHECK(test_words[18] == 12ul && test_words[19] == 8192ul &&
          test_words[20] == 0ul);
}

static void test_state_and_draw(void)
{
    static const v9x_u32 pairs[4] = { 1ul, 0ul, 30ul, 2ul };
    static const v9x_u32 triples[3] = { 0ul, 2ul, 4ul };
    struct v9x_svga3d_decl decls[2];
    struct v9x_svga3d_stream stream;

    test_start(&stream, TEST_WORDS);
    v9x_svga3d_set_render_states(&stream, 3ul, pairs, 2ul);
    v9x_svga3d_set_texture_states(&stream, 3ul, triples, 1ul);
    CHECK(test_words[0] == 1049ul && test_words[1] == 20ul);
    CHECK(test_words[2] == 3ul && test_words[5] == 30ul &&
          test_words[6] == 2ul);
    CHECK(test_words[7] == 1051ul && test_words[8] == 16ul);
    CHECK(test_words[9] == 3ul && test_words[12] == 4ul);

    decls[0].type = V9X_SVGA3D_DECLTYPE_FLOAT4;
    decls[0].usage = V9X_SVGA3D_DECLUSAGE_POSITIONT;
    decls[0].usage_index = 0ul;
    decls[0].offset = 0ul;
    decls[1].type = V9X_SVGA3D_DECLTYPE_D3DCOLOR;
    decls[1].usage = V9X_SVGA3D_DECLUSAGE_COLOR;
    decls[1].usage_index = 0ul;
    decls[1].offset = 16ul;
    test_start(&stream, TEST_WORDS);
    v9x_svga3d_draw_triangles(&stream, 3ul, 9ul, 28ul, decls, 2ul, 1ul);
    CHECK(stream.count == 2ul + 3ul + 18ul + 7ul);
    CHECK(test_words[0] == 1063ul && test_words[1] == 112ul);
    CHECK(test_words[3] == 2ul && test_words[4] == 1ul);
    CHECK(test_words[5] == 3ul && test_words[7] == 9ul);
    CHECK(test_words[9] == 9ul && test_words[11] == 28ul);
    CHECK(test_words[14] == 4ul && test_words[16] == 10ul &&
          test_words[19] == 16ul);
    /* A triangle list of one, with no index buffer. */
    CHECK(test_words[23] == 1ul && test_words[24] == 1ul);
    CHECK(test_words[25] == 0xfffffffful && test_words[29] == 0ul);
}

/* A command that does not fit leaves nothing behind and closes the stream,
 * so a later shorter one cannot slip in after the gap. */
static void test_overflow(void)
{
    struct v9x_svga3d_stream stream;

    test_start(&stream, 13ul);
    v9x_svga3d_define_surface(&stream, 1ul, 0ul, 1ul, 1ul, 1ul);
    CHECK(stream.overflow == V9X_TRUE && stream.count == 0ul);
    CHECK(test_words[0] == TEST_GUARD);
    v9x_svga3d_fence(&stream, 1ul);
    CHECK(stream.count == 0ul && test_words[0] == TEST_GUARD);
}

static void test_pad_lap(void)
{
    struct v9x_svga3d_stream stream;

    /* Even: fences alone bring the lap to its end. */
    test_start(&stream, TEST_WORDS);
    CHECK(v9x_svga3d_pad_lap(&stream, 20ul, 40ul, 5ul) == 0ul);
    CHECK(stream.count == 20ul);
    CHECK(test_words[0] == 30ul && test_words[1] == 5ul);

    /* Odd: the five-word update first. */
    test_start(&stream, TEST_WORDS);
    CHECK(v9x_svga3d_pad_lap(&stream, 21ul, 40ul, 5ul) == 0ul);
    CHECK(stream.count == 19ul && test_words[0] == V9X_SVGA_CMD_UPDATE);
    CHECK(test_words[5] == 30ul);

    /* Odd with no room for the update before the end: a second lap. */
    test_start(&stream, TEST_WORDS);
    CHECK(v9x_svga3d_pad_lap(&stream, 37ul, 40ul, 5ul) == 0ul);
    CHECK(stream.count == 43ul);

    /* Already there. */
    test_start(&stream, TEST_WORDS);
    CHECK(v9x_svga3d_pad_lap(&stream, 80ul, 40ul, 5ul) == 0ul);
    CHECK(stream.count == 0ul);

    /* A stream shorter than the lap: the rest is the next call's. */
    test_start(&stream, 10ul);
    CHECK(v9x_svga3d_pad_lap(&stream, 20ul, 40ul, 5ul) == 10ul);
    CHECK(stream.count == 10ul && stream.overflow == V9X_FALSE);
    CHECK(test_words[10] == TEST_GUARD);
    v9x_svga3d_begin(&stream, test_words, TEST_WORDS);
    CHECK(v9x_svga3d_pad_lap(&stream, 30ul, 40ul, 5ul) == 0ul);
    CHECK(stream.count == 10ul);
}

static void test_guest_backed(void)
{
    struct v9x_svga3d_stream stream;

    test_start(&stream, TEST_WORDS);
    v9x_svga3d_set_otable(&stream, V9X_SVGA3D_OTABLE_CONTEXT, 0x1234ul,
                          4096ul, V9X_SVGA3D_MOBFMT_PT_0);
    v9x_svga3d_define_mob(&stream, 9ul, V9X_SVGA3D_MOBFMT_RANGE, 0x1240ul,
                          16384ul);
    CHECK(test_words[0] == 1091ul && test_words[1] == 20ul);
    /* Table, page, size, nothing valid, format. */
    CHECK(test_words[2] == 2ul && test_words[3] == 0x1234ul &&
          test_words[4] == 4096ul && test_words[5] == 0ul &&
          test_words[6] == 0ul);
    CHECK(test_words[7] == 1093ul && test_words[8] == 16ul);
    CHECK(test_words[9] == 9ul && test_words[10] == 3ul &&
          test_words[11] == 0x1240ul && test_words[12] == 16384ul);

    test_start(&stream, TEST_WORDS);
    v9x_svga3d_define_gb_surface(&stream, 7ul, 0x40ul, V9X_SVGA3D_A8R8G8B8,
                                 64ul, 32ul);
    v9x_svga3d_bind_gb_surface(&stream, 7ul, 9ul);
    v9x_svga3d_update_gb_surface(&stream, 7ul);
    v9x_svga3d_readback_gb_surface(&stream, 7ul);
    CHECK(test_words[0] == 1097ul && test_words[1] == 36ul);
    CHECK(test_words[2] == 7ul && test_words[3] == 0x40ul &&
          test_words[4] == 2ul && test_words[5] == 1ul);
    CHECK(test_words[8] == 64ul && test_words[9] == 32ul &&
          test_words[10] == 1ul);
    CHECK(test_words[11] == 1099ul && test_words[12] == 8ul &&
          test_words[13] == 7ul && test_words[14] == 9ul);
    CHECK(test_words[15] == 1102ul && test_words[17] == 7ul);
    CHECK(test_words[18] == 1104ul && test_words[20] == 7ul);

    test_start(&stream, TEST_WORDS);
    v9x_svga3d_bind_gb_surface_pitch(&stream, 7ul, 9ul, 2048ul);
    CHECK(stream.count == 5ul);
    CHECK(test_words[0] == 1132ul && test_words[1] == 12ul &&
          test_words[2] == 7ul && test_words[3] == 9ul &&
          test_words[4] == 2048ul);

    test_start(&stream, TEST_WORDS);
    v9x_svga3d_define_gb_context(&stream, 3ul, 9ul);
    v9x_svga3d_destroy_gb_context(&stream, 3ul);
    v9x_svga3d_destroy_gb_surface(&stream, 7ul);
    v9x_svga3d_destroy_mob(&stream, 9ul);
    CHECK(test_words[0] == 1107ul && test_words[2] == 3ul);
    CHECK(test_words[3] == 1109ul && test_words[4] == 12ul);
    CHECK(test_words[5] == 3ul && test_words[6] == 9ul &&
          test_words[7] == 0ul);
    CHECK(test_words[8] == 1108ul && test_words[11] == 1098ul &&
          test_words[14] == 1094ul && test_words[16] == 9ul);
    CHECK(stream.count == 17ul && stream.overflow == V9X_FALSE);
}

static void test_engine_commands(void)
{
    struct v9x_svga3d_stream stream;
    struct v9x_svga3d_rect rect;

    rect.x = 10ul;
    rect.y = 20ul;
    rect.width = 30ul;
    rect.height = 40ul;
    test_start(&stream, TEST_WORDS);
    v9x_svga3d_clear_rect(&stream, 3ul,
                          V9X_SVGA3D_CLEAR_DEPTH | V9X_SVGA3D_CLEAR_STENCIL,
                          0ul, 0x3f800000ul, 0x55ul, &rect);
    CHECK(stream.count == 11ul && test_words[0] == 1057ul);
    CHECK(test_words[3] == 6ul && test_words[5] == 0x3f800000ul &&
          test_words[6] == 0x55ul);
    CHECK(test_words[7] == 10ul && test_words[8] == 20ul &&
          test_words[9] == 30ul && test_words[10] == 40ul);

    test_start(&stream, TEST_WORDS);
    v9x_svga3d_set_scissor(&stream, 3ul, &rect);
    CHECK(stream.count == 7ul && test_words[0] == 1064ul &&
          test_words[1] == 20ul && test_words[2] == 3ul &&
          test_words[3] == 10ul && test_words[6] == 40ul);

    test_start(&stream, TEST_WORDS);
    v9x_svga3d_define_gb_mipmap(&stream, 7ul, 0x20ul, V9X_SVGA3D_R5G6B5,
                                64ul, 32ul, 7ul);
    CHECK(stream.count == 11ul && test_words[0] == 1097ul &&
          test_words[4] == 3ul && test_words[5] == 7ul &&
          test_words[8] == 64ul && test_words[9] == 32ul &&
          test_words[10] == 1ul);

    /* Image id (sid, face, mip), then the box: x y z, width height depth. */
    test_start(&stream, TEST_WORDS);
    v9x_svga3d_update_gb_bytes(&stream, 9ul, 4096ul, 96ul);
    CHECK(stream.count == 11ul && test_words[0] == 1101ul &&
          test_words[1] == 36ul && test_words[2] == 9ul &&
          test_words[4] == 0ul);
    CHECK(test_words[5] == 4096ul && test_words[6] == 0ul &&
          test_words[7] == 0ul && test_words[8] == 96ul &&
          test_words[9] == 1ul && test_words[10] == 1ul);
}

/* SVGA3dCmdDefineGBShader, SVGA3dCmdBindGBShader, SVGA3dCmdSetShader,
 * SVGA3dCmdSetGBShaderConstInline: type 2 is a pixel shader. */
static void test_shader_commands(void)
{
    static const v9x_u32 values[8] = { 1ul, 2ul, 3ul, 4ul, 5ul, 6ul, 7ul,
                                       8ul };
    struct v9x_svga3d_stream stream;

    test_start(&stream, TEST_WORDS);
    v9x_svga3d_define_gb_pixel_shader(&stream, 5ul, 48ul, 3ul, 8192ul);
    CHECK(stream.count == 10ul && test_words[0] == 1112ul &&
          test_words[1] == 12ul && test_words[2] == 5ul &&
          test_words[3] == 2ul && test_words[4] == 48ul);
    CHECK(test_words[5] == 1114ul && test_words[6] == 12ul &&
          test_words[7] == 5ul && test_words[8] == 3ul &&
          test_words[9] == 8192ul);

    test_start(&stream, TEST_WORDS);
    v9x_svga3d_set_pixel_shader(&stream, 1ul, 5ul);
    v9x_svga3d_destroy_gb_shader(&stream, 5ul);
    CHECK(stream.count == 8ul && test_words[0] == 1061ul &&
          test_words[1] == 12ul && test_words[2] == 1ul &&
          test_words[3] == 2ul && test_words[4] == 5ul);
    CHECK(test_words[5] == 1113ul && test_words[6] == 4ul &&
          test_words[7] == 5ul);

    test_start(&stream, TEST_WORDS);
    v9x_svga3d_set_pixel_constants(&stream, 1ul, V9X_SVGA3D_CONST_BOOL, 3ul,
                                   values, 2ul);
    CHECK(stream.count == 8ul && test_words[1] == 24ul &&
          test_words[3] == 3ul && test_words[5] == 2ul &&
          test_words[7] == 2ul);

    test_start(&stream, TEST_WORDS);
    v9x_svga3d_define_gb_volume(&stream, 7ul, 0x8000ul, V9X_SVGA3D_A8R8G8B8,
                                16ul, 8ul, 4ul, 5ul);
    CHECK(stream.count == 11ul && test_words[3] == 0x8000ul &&
          test_words[5] == 5ul && test_words[9] == 8ul &&
          test_words[10] == 4ul);

    test_start(&stream, TEST_WORDS);
    v9x_svga3d_set_pixel_constants(&stream, 1ul, V9X_SVGA3D_CONST_FLOAT,
                                   10ul, values, 2ul);
    CHECK(stream.count == 14ul && test_words[0] == 1130ul &&
          test_words[1] == 48ul && test_words[2] == 1ul &&
          test_words[3] == 10ul && test_words[4] == 2ul &&
          test_words[5] == 0ul && test_words[6] == 1ul &&
          test_words[13] == 8ul);
}

static struct v9x_svga3d_pool test_pool_state;

static void test_pool(void)
{
    struct v9x_svga3d_pool *pool = &test_pool_state;

    v9x_svga3d_pool_init(pool, 100ul, 40ul);
    CHECK(pool->free_pages == 60ul);
    CHECK(v9x_svga3d_pool_take(pool, 0ul) == V9X_SVGA3D_POOL_NONE);
    CHECK(v9x_svga3d_pool_take(pool, 61ul) == V9X_SVGA3D_POOL_NONE);
    /* First fit, past the reserved pages and across a bitmap word. */
    CHECK(v9x_svga3d_pool_take(pool, 30ul) == 40ul);
    CHECK(v9x_svga3d_pool_take(pool, 10ul) == 70ul);
    CHECK(v9x_svga3d_pool_take(pool, 20ul) == 80ul);
    CHECK(pool->free_pages == 0ul);
    CHECK(v9x_svga3d_pool_take(pool, 1ul) == V9X_SVGA3D_POOL_NONE);
    /* Two holes that do not touch hold no run across them. */
    v9x_svga3d_pool_give(pool, 40ul, 30ul);
    v9x_svga3d_pool_give(pool, 80ul, 20ul);
    CHECK(pool->free_pages == 50ul);
    CHECK(v9x_svga3d_pool_take(pool, 31ul) == V9X_SVGA3D_POOL_NONE);
    v9x_svga3d_pool_give(pool, 70ul, 10ul);
    CHECK(v9x_svga3d_pool_take(pool, 60ul) == 40ul);
    /* A run outside the block changes nothing. */
    v9x_svga3d_pool_give(pool, 90ul, 20ul);
    CHECK(pool->free_pages == 0ul);
    /* The whole bitmap, whose last word is full. */
    v9x_svga3d_pool_init(pool, V9X_SVGA3D_POOL_PAGES_MAX + 1ul, 0ul);
    CHECK(v9x_svga3d_pool_take(pool, V9X_SVGA3D_POOL_PAGES_MAX) == 0ul);
    CHECK(v9x_svga3d_pool_take(pool, 1ul) == V9X_SVGA3D_POOL_NONE);
}

unsigned int v9x_run_svga3d_cmd_tests(void)
{
    failures = 0u;
    test_engine_commands();
    test_shader_commands();
    test_pool();
    test_guest_backed();
    test_surface_and_context();
    test_clear_and_dma();
    test_state_and_draw();
    test_overflow();
    test_pad_lap();
    return failures;
}
