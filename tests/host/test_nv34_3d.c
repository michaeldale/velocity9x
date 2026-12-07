#include <stdio.h>
#include <string.h>

#include "velocity9x/nv34_3d.h"

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

/* The header for subchannel 7: count << 18 | 7 << 13 | method. */
#define HEADER(method, count) (((unsigned long)(count) << 18) | 0xe000ul | \
                               (unsigned long)(method))

/* The index of the word after the first header for a method, or 0. */
static unsigned long find_method(const struct v9x_nv34_3d_stream *stream,
                                 unsigned long method, unsigned long count)
{
    unsigned long i = 0ul;

    while (i < stream->count) {
        unsigned long header = stream->words[i];
        unsigned long n = header >> 18;

        if (header == HEADER(method, count)) {
            return i + 1ul;
        }
        i += 1ul + n;
    }
    return 0ul;
}

/* Every word is either a header or data its header counted: walking the
 * stream by counts lands exactly on its end. */
static int stream_walks(const struct v9x_nv34_3d_stream *stream)
{
    unsigned long i = 0ul;

    while (i < stream->count) {
        unsigned long header = stream->words[i];

        if ((header & 0xe000ul) != 0xe000ul || (header >> 18) == 0ul) {
            return 0;
        }
        i += 1ul + (header >> 18);
    }
    return i == stream->count;
}

static void test_float(void)
{
    CHECK(v9x_nv34_3d_float(0l) == 0x00000000ul);
    CHECK(v9x_nv34_3d_float(1l) == 0x3f800000ul);
    CHECK(v9x_nv34_3d_float(-1l) == 0xbf800000ul);
    CHECK(v9x_nv34_3d_float(2l) == 0x40000000ul);
    CHECK(v9x_nv34_3d_float(64l) == 0x42800000ul);
    CHECK(v9x_nv34_3d_float(255l) == 0x437f0000ul);
    CHECK(v9x_nv34_3d_float(1280l) == 0x44a00000ul);
    CHECK(v9x_nv34_3d_float(16777215l) == 0x4b7ffffful);
}

/* The Phase 1 probe's target: X8R8G8B8 at 8 MiB, Z24S8 64 KiB later. */
static void test_init_32(void)
{
    static struct v9x_nv34_3d_stream stream;
    struct v9x_nv34_3d_target target;
    unsigned long at;

    memset(&stream, 0, sizeof(stream));
    target.colour_offset = 0x00800000ul;
    target.depth_offset = 0x00810000ul;
    target.pitch_bytes = 1024ul;
    target.depth_pitch_bytes = 0ul;
    target.depth_bytes_per_pixel = 0ul;
    target.bytes_per_pixel = 4ul;
    target.width = 256ul;
    target.height = 64ul;

    CHECK(v9x_nv34_3d_build_init(&target, &stream) == V9X_STATUS_OK);
    CHECK(stream.overflow == 0ul);
    CHECK(stream_walks(&stream));

    /* The bind comes first. */
    CHECK(stream.words[0] == HEADER(0x0000, 1));
    CHECK(stream.words[1] == V9X_NV34_3D_HANDLE);

    /* Colour 0 and zeta in video memory. */
    at = find_method(&stream, 0x0194ul, 2ul);
    CHECK(at != 0ul);
    if (at != 0ul) {
        CHECK(stream.words[at] == V9X_NV34_3D_VRAM_HANDLE);
        CHECK(stream.words[at + 1ul] == V9X_NV34_3D_VRAM_HANDLE);
    }

    /* RT_HORIZ, RT_VERT, RT_FORMAT, COLOR0_PITCH, COLOR0_OFFSET. */
    at = find_method(&stream, 0x0200ul, 5ul);
    CHECK(at != 0ul);
    if (at != 0ul) {
        CHECK(stream.words[at] == (256ul << 16));
        CHECK(stream.words[at + 1ul] == (64ul << 16));
        /* A8R8G8B8 (8) with alpha masked, Z24S8 (40h), linear (100h). */
        CHECK(stream.words[at + 2ul] == 0x00000148ul);
        CHECK(stream.words[at + 3ul] == ((1024ul << 16) | 1024ul));
        CHECK(stream.words[at + 4ul] == 0x00800000ul);
    }
    at = find_method(&stream, 0x0214ul, 1ul);
    CHECK(at != 0ul && stream.words[at] == 0x00810000ul);

    /* 03B0h, Mesa's pre-NV40 value: without it no stencil op writes
     * (boot 46, /p3d /s3b0). */
    at = find_method(&stream, 0x03b0ul, 1ul);
    CHECK(at != 0ul && stream.words[at] == 0x00100000ul);

    /* Register combiners off, dither off. */
    at = find_method(&stream, 0x08fcul, 1ul);
    CHECK(at != 0ul && stream.words[at] == 0ul);
    at = find_method(&stream, 0x0300ul, 1ul);
    CHECK(at != 0ul && stream.words[at] == 0ul);

    /* The identity matrices. */
    at = find_method(&stream, 0x0480ul, 16ul);
    CHECK(at != 0ul);
    if (at != 0ul) {
        CHECK(stream.words[at] == 0x3f800000ul);
        CHECK(stream.words[at + 1ul] == 0ul);
        CHECK(stream.words[at + 5ul] == 0x3f800000ul);
        CHECK(stream.words[at + 15ul] == 0x3f800000ul);
    }
}

static void test_init_16_and_refusals(void)
{
    static struct v9x_nv34_3d_stream stream;
    struct v9x_nv34_3d_target target;
    unsigned long at;

    memset(&stream, 0, sizeof(stream));
    target.colour_offset = 0x00800000ul;
    target.depth_offset = 0x00810000ul;
    target.pitch_bytes = 1024ul;
    target.depth_pitch_bytes = 0ul;
    target.depth_bytes_per_pixel = 0ul;
    target.bytes_per_pixel = 2ul;
    target.width = 256ul;
    target.height = 64ul;
    CHECK(v9x_nv34_3d_build_init(&target, &stream) == V9X_STATUS_OK);
    at = find_method(&stream, 0x0200ul, 5ul);
    CHECK(at != 0ul && stream.words[at + 2ul] == 0x00000123ul);

    /* A misaligned offset, a pitch shorter than a row, 3 bytes a pixel. */
    target.colour_offset = 0x00800020ul;
    CHECK(v9x_nv34_3d_build_init(&target, &stream) == V9X_STATUS_UNSUPPORTED);
    target.colour_offset = 0x00800000ul;
    target.pitch_bytes = 448ul;
    CHECK(v9x_nv34_3d_build_init(&target, &stream) == V9X_STATUS_UNSUPPORTED);
    target.pitch_bytes = 1024ul;
    target.depth_pitch_bytes = 0ul;
    target.depth_bytes_per_pixel = 0ul;
    target.bytes_per_pixel = 3ul;
    CHECK(v9x_nv34_3d_build_init(&target, &stream) == V9X_STATUS_UNSUPPORTED);

    /* 32 bpp over Z16 (V9XD32's pair): the depth pitch is held to the
     * depth row, 256 x 2 = 512, not the colour row's 1024; RT_FORMAT
     * A8R8G8B8 (8) with Z16 (20h), linear; RT_PITCH zeta in the high
     * half. */
    target.bytes_per_pixel = 4ul;
    target.depth_bytes_per_pixel = 2ul;
    target.depth_pitch_bytes = 512ul;
    memset(&stream, 0, sizeof(stream));
    CHECK(v9x_nv34_3d_build_init(&target, &stream) == V9X_STATUS_OK);
    at = find_method(&stream, 0x0200ul, 5ul);
    CHECK(at != 0ul && stream.words[at + 2ul] == 0x00000128ul &&
          stream.words[at + 3ul] == ((512ul << 16) | 1024ul));
    target.depth_pitch_bytes = 448ul;
    CHECK(v9x_nv34_3d_build_init(&target, &stream) == V9X_STATUS_UNSUPPORTED);
}

static void test_program_and_rect(void)
{
    static struct v9x_nv34_3d_stream stream;
    const unsigned long red[4] = { 0x3f800000ul, 0ul, 0ul, 0x3f800000ul };
    unsigned long at;

    memset(&stream, 0, sizeof(stream));
    CHECK(v9x_nv34_3d_build_program(0x00820000ul, 0ul, 1ul, &stream) ==
          V9X_STATUS_OK);
    at = find_method(&stream, 0x08e4ul, 1ul);
    CHECK(at != 0ul && stream.words[at] == 0x00820001ul);
    at = find_method(&stream, 0x023cul, 1ul);
    CHECK(at != 0ul && stream.words[at] == 1ul);
    CHECK(v9x_nv34_3d_build_program(0x00820040ul, 0ul, 0ul, &stream) ==
          V9X_STATUS_UNSUPPORTED);

    /* MOV H0, f[COL0] with END, then Mesa's NOP+END. */
    CHECK(v9x_nv34_3d_fp_colour[0] == 0x01003e81ul);
    CHECK((v9x_nv34_3d_fp_colour[0] & 1ul) == 1ul);
    CHECK(v9x_nv34_3d_fp_colour[4] == 0x00000001ul);

    memset(&stream, 0, sizeof(stream));
    CHECK(v9x_nv34_3d_build_rect(16ul, 8ul, 48ul, 24ul, red, &stream) ==
          V9X_STATUS_OK);
    CHECK(stream_walks(&stream));
    CHECK(stream.words[0] == HEADER(0x1808, 1) && stream.words[1] == 5ul);
    CHECK(stream.words[stream.count - 2ul] == HEADER(0x1808, 1));
    CHECK(stream.words[stream.count - 1ul] == 0ul);
    /* Six vertices, each colour then position. */
    CHECK(stream.count == 2ul + 6ul * 10ul + 2ul);
    CHECK(stream.words[2] == HEADER(0x1c30, 4));
    CHECK(stream.words[7] == HEADER(0x1c00, 4));
    CHECK(stream.words[8] == 0x41800000ul);   /* x 16 */
    CHECK(stream.words[9] == 0x41000000ul);   /* y 8  */
    CHECK(v9x_nv34_3d_build_rect(48ul, 8ul, 16ul, 24ul, red, &stream) ==
          V9X_STATUS_UNSUPPORTED);
}

/* nv34_gr_chan_new's image, spot-checked: a single word, both ends of a
 * run, the strided loop's first and last group and its gap, the image's
 * last float, and zeros around them. */
static void test_context(void)
{
    unsigned long offset;
    unsigned long nonzero = 0ul;

    CHECK(v9x_nv34_3d_context_value(0x0028ul) == 0x00000001ul);
    CHECK(v9x_nv34_3d_context_value(0x0024ul) == 0ul);
    CHECK(v9x_nv34_3d_context_value(0x04d4ul) == 0x0fff0000ul);
    CHECK(v9x_nv34_3d_context_value(0x04d8ul) == 0x0fff0000ul);
    CHECK(v9x_nv34_3d_context_value(0x04dcul) == 0ul);
    CHECK(v9x_nv34_3d_context_value(0x0538ul) == 0x07ff0000ul);
    CHECK(v9x_nv34_3d_context_value(0x053cul) == 0ul);
    CHECK(v9x_nv34_3d_context_value(0x15acul) == 0x10700ff9ul);
    CHECK(v9x_nv34_3d_context_value(0x15b0ul) == 0x0436086cul);
    CHECK(v9x_nv34_3d_context_value(0x15b4ul) == 0x000c001bul);
    CHECK(v9x_nv34_3d_context_value(0x15b8ul) == 0ul);
    CHECK(v9x_nv34_3d_context_value(0x271cul) == 0x10700ff9ul);
    CHECK(v9x_nv34_3d_context_value(0x2724ul) == 0x000c001bul);
    CHECK(v9x_nv34_3d_context_value(0x2728ul) == 0ul);
    CHECK(v9x_nv34_3d_context_value(0x272cul) == 0ul);
    CHECK(v9x_nv34_3d_context_value(0x2758ul) == 0x0000fffful);
    CHECK(v9x_nv34_3d_context_value(0x2f00ul) == 0xbf800000ul);
    CHECK(v9x_nv34_3d_context_value(0x2f01ul) == 0ul);
    CHECK(v9x_nv34_3d_context_value(V9X_NV34_3D_CONTEXT_BYTES) == 0ul);

    /* nv34_gr_chan_new writes 29 single words, 106 run words (2, six runs
     * of 16, 4 and 4) and 280 groups of three. */
    for (offset = 0ul; offset < V9X_NV34_3D_CONTEXT_BYTES; offset += 4ul) {
        if (v9x_nv34_3d_context_value(offset) != 0ul) {
            ++nonzero;
        }
    }
    CHECK(nonzero == 29ul + 106ul + 280ul * 3ul);
}

static void set_src(struct v9x_nv34_fp_src *src, unsigned long kind,
                    unsigned long index)
{
    src->kind = kind;
    src->index = index;
    src->swizzle = V9X_NV34_FP_SWZ_XYZW;
    src->negate = 0ul;
}

/*
 * The encoder against words from the sources: xf86-video-nouveau's
 * PFP_PASS (nv30_exa.c: TXP H0, f[TEX0], t[0]; TXP H1, f[TEX1], t[1]
 * with END) word 0 for word 0, and source 0 as its 1C9DC801h; and the
 * colour program the probe ran on M-28DFMK (MOV H0, f[COL0]).
 */
static void test_encoder(void)
{
    static struct v9x_nv34_fp fp;
    struct v9x_nv34_fp_insn insn;

    memset(&insn, 0, sizeof(insn));
    v9x_nv34_fp_init(&fp);
    insn.opcode = V9X_NV34_FP_OP_TXP;
    insn.dst = 0ul;
    insn.dst_half = 1ul;
    insn.mask = V9X_NV34_FP_MASK_XYZW;
    insn.unit = 0ul;
    set_src(&insn.src[0], V9X_NV34_FP_SRC_INPUT, V9X_NV34_FP_IN_TEX(0ul));
    CHECK(v9x_nv34_fp_emit(&fp, &insn) == V9X_STATUS_OK);
    insn.dst = 1ul;
    insn.unit = 1ul;
    set_src(&insn.src[0], V9X_NV34_FP_SRC_INPUT, V9X_NV34_FP_IN_TEX(1ul));
    CHECK(v9x_nv34_fp_emit(&fp, &insn) == V9X_STATUS_OK);
    CHECK(v9x_nv34_fp_end(&fp) == V9X_STATUS_OK);
    CHECK(fp.words[0] == 0x18009e80ul);
    CHECK(fp.words[1] == 0x1c9dc801ul);
    CHECK(fp.words[4] == 0x1802be83ul);
    CHECK(fp.words[5] == 0x1c9dc801ul);
    CHECK(fp.words[8] == 0x00000001ul);
    CHECK(fp.count == 12ul);
    CHECK(fp.control == 0ul);

    memset(&insn, 0, sizeof(insn));
    v9x_nv34_fp_init(&fp);
    insn.opcode = V9X_NV34_FP_OP_MOV;
    insn.dst_half = 1ul;
    insn.mask = V9X_NV34_FP_MASK_XYZW;
    set_src(&insn.src[0], V9X_NV34_FP_SRC_INPUT, V9X_NV34_FP_IN_COL0);
    CHECK(v9x_nv34_fp_emit(&fp, &insn) == V9X_STATUS_OK);
    CHECK(v9x_nv34_fp_end(&fp) == V9X_STATUS_OK);
    CHECK(fp.words[0] == v9x_nv34_3d_fp_colour[0]);
    CHECK(fp.words[1] == v9x_nv34_3d_fp_colour[1]);

    /* A constant follows its instruction; two inputs are refused. */
    memset(&insn, 0, sizeof(insn));
    v9x_nv34_fp_init(&fp);
    insn.opcode = V9X_NV34_FP_OP_MUL;
    insn.dst = 2ul;
    insn.mask = V9X_NV34_FP_MASK_XYZW;
    set_src(&insn.src[0], V9X_NV34_FP_SRC_INPUT, V9X_NV34_FP_IN_COL0);
    set_src(&insn.src[1], V9X_NV34_FP_SRC_CONST, 0ul);
    insn.constant[0] = 0x3f000000ul;
    CHECK(v9x_nv34_fp_emit(&fp, &insn) == V9X_STATUS_OK);
    CHECK(fp.count == 8ul && fp.words[4] == 0x3f000000ul);
    CHECK((fp.words[2] & 3ul) == 2ul);
    CHECK(v9x_nv34_fp_end(&fp) == V9X_STATUS_OK);
    CHECK((fp.words[0] & 1ul) == 1ul);
    CHECK(fp.regs == 3ul && fp.control == 1ul);
    set_src(&insn.src[1], V9X_NV34_FP_SRC_INPUT, V9X_NV34_FP_IN_COL1);
    CHECK(v9x_nv34_fp_emit(&fp, &insn) == V9X_STATUS_UNSUPPORTED);
}

/* A unit's eight words for an 8x8 A8R8G8B8 RECT texture, pitch 64, as
 * nv30_fragtex_validate would send them; depth and clear words. */
static void test_texture_depth_clear(void)
{
    static struct v9x_nv34_3d_stream stream;
    struct v9x_nv34_3d_texture tex;
    unsigned long at;

    memset(&stream, 0, sizeof(stream));
    tex.offset = 0x00828000ul;
    tex.format = V9X_NV34_3D_TEXFMT_A8R8G8B8_RECT;
    tex.width = 8ul;
    tex.height = 8ul;
    tex.pitch_bytes = 64ul;
    tex.wrap = V9X_NV34_3D_WRAP_CLAMP_EDGE;
    tex.filter = V9X_NV34_3D_FILTER_NEAREST;
    tex.levels = 1ul;
    CHECK(v9x_nv34_3d_build_texture(&stream, 0ul, &tex) == V9X_STATUS_OK);
    at = find_method(&stream, 0x1a00ul, 8ul);
    CHECK(at != 0ul);
    if (at != 0ul) {
        CHECK(stream.words[at] == 0x00828000ul);
        CHECK(stream.words[at + 1ul] == 0x03311229ul);
        CHECK(stream.words[at + 2ul] == 0x00030303ul);
        CHECK(stream.words[at + 3ul] == 0x40000000ul);
        CHECK(stream.words[at + 4ul] == 0x0040aae4ul);
        CHECK(stream.words[at + 5ul] == 0x01012000ul);
        CHECK(stream.words[at + 6ul] == 0x00080008ul);
    }
    tex.width = 6ul;
    CHECK(v9x_nv34_3d_build_texture(&stream, 0ul, &tex) ==
          V9X_STATUS_UNSUPPORTED);

    /* Swizzled, two levels: MIPMAP, no pitch, MAX_LOD 1; R5G6B5 gets
     * alpha ONE (A9E4h). */
    memset(&stream, 0, sizeof(stream));
    tex.width = 8ul;
    tex.format = V9X_NV34_3D_TEXFMT_A8R8G8B8;
    tex.levels = 2ul;
    tex.filter = V9X_NV34_3D_FILTER_NEAREST_MIP_NEAREST;
    CHECK(v9x_nv34_3d_build_texture(&stream, 0ul, &tex) == V9X_STATUS_OK);
    at = find_method(&stream, 0x1a00ul, 8ul);
    CHECK(at != 0ul);
    if (at != 0ul) {
        CHECK(stream.words[at + 1ul] == 0x03390629ul);
        CHECK(stream.words[at + 3ul] == 0x40004000ul);
        CHECK(stream.words[at + 4ul] == 0x0000aae4ul);
        CHECK(stream.words[at + 5ul] == 0x01032000ul);
    }
    memset(&stream, 0, sizeof(stream));
    tex.format = V9X_NV34_3D_TEXFMT_R5G6B5;
    tex.levels = 1ul;
    CHECK(v9x_nv34_3d_build_texture(&stream, 0ul, &tex) == V9X_STATUS_OK);
    at = find_method(&stream, 0x1a00ul, 8ul);
    CHECK(at != 0ul && stream.words[at + 4ul] == 0x0000a9e4ul);
    tex.format = V9X_NV34_3D_TEXFMT_A8R8G8B8_RECT;
    tex.levels = 2ul;
    CHECK(v9x_nv34_3d_build_texture(&stream, 0ul, &tex) ==
          V9X_STATUS_UNSUPPORTED);

    /* Mesa's swizzle2d_ptr order, and packed level offsets. */
    CHECK(v9x_nv34_3d_swizzle_index(1ul, 0ul, 8ul, 8ul) == 1ul);
    CHECK(v9x_nv34_3d_swizzle_index(0ul, 1ul, 8ul, 8ul) == 2ul);
    CHECK(v9x_nv34_3d_swizzle_index(2ul, 0ul, 8ul, 8ul) == 4ul);
    CHECK(v9x_nv34_3d_swizzle_index(7ul, 7ul, 8ul, 8ul) == 63ul);
    CHECK(v9x_nv34_3d_swizzle_index(5ul, 1ul, 8ul, 4ul) == 19ul);
    CHECK(v9x_nv34_3d_swizzle_index(1ul, 5ul, 4ul, 8ul) == 16ul + 3ul);
    CHECK(v9x_nv34_3d_level_offset(V9X_NV34_3D_TEXFMT_A8R8G8B8, 8ul, 8ul,
                                   2ul) == 320ul);
    CHECK(v9x_nv34_3d_level_offset(V9X_NV34_3D_TEXFMT_R5G6B5, 8ul, 4ul,
                                   1ul) == 64ul);
    CHECK(v9x_nv34_3d_level_offset(V9X_NV34_3D_TEXFMT_DXT1, 8ul, 8ul,
                                   1ul) == 32ul);
    CHECK(v9x_nv34_3d_level_offset(V9X_NV34_3D_TEXFMT_DXT1, 8ul, 8ul,
                                   3ul) == 32ul + 8ul + 8ul);

    /* nv30_draw.c's words, inputs and outputs 0, 3, 8, END on the last. */
    memset(&stream, 0, sizeof(stream));
    v9x_nv34_3d_build_passthrough(&stream);
    CHECK(stream_walks(&stream));
    CHECK(stream.words[0] == HEADER(0x1e9c, 1) && stream.words[1] == 0ul);
    CHECK(stream.words[2] == HEADER(0x0b80, 4));
    CHECK(stream.words[3] == 0x001f38d8ul && stream.words[4] == 0x0080001bul);
    CHECK(stream.words[6] == 0x2000f800ul);
    CHECK(stream.words[8] == 0x001f38d8ul && stream.words[9] == 0x0080061bul);
    CHECK(stream.words[11] == 0x2000f80cul);
    CHECK(stream.words[14] == 0x0080101bul);
    CHECK(stream.words[16] == 0x2000f821ul);
    at = find_method(&stream, 0x1e94ul, 1ul);
    CHECK(at != 0ul && stream.words[at] == 0x103ul);

    memset(&stream, 0, sizeof(stream));
    v9x_nv34_3d_build_depth(&stream, 1ul, 1ul, V9X_NV34_3D_DEPTH_LESS);
    CHECK(stream.words[0] == HEADER(0x0a6c, 3));
    CHECK(stream.words[1] == 0x201ul && stream.words[2] == 1ul &&
          stream.words[3] == 1ul);

    memset(&stream, 0, sizeof(stream));
    v9x_nv34_3d_build_clear(&stream, V9X_NV34_3D_CLEAR_DEPTH |
                            V9X_NV34_3D_CLEAR_STENCIL, 0xffffff00ul, 0ul);
    CHECK(stream_walks(&stream) && stream.count == 12ul);
    CHECK(stream.words[0] == HEADER(0x1d8c, 1) &&
          stream.words[1] == 0xffffff00ul);
    CHECK(stream.words[4] == HEADER(0x1d94, 1) && stream.words[5] == 3ul);
}

/* The keyed fixed-function builder: instruction by instruction for
 * MODULATE/MODULATE, and the fog constant's place for a fogged,
 * specular DIFFUSE program. */
static void test_ffp(void)
{
    static struct v9x_nv34_fp fp;
    struct v9x_nv34_ffp_key key;
    unsigned long fog_word;
    unsigned long texcoords;

    memset(&key, 0, sizeof(key));
    key.colour_op = V9X_NV34_FFP_MODULATE;
    key.alpha_op = V9X_NV34_FFP_MODULATE;
    CHECK(v9x_nv34_ffp_build(&key, &fp, &fog_word, &texcoords) ==
          V9X_STATUS_OK);
    CHECK(texcoords == 1ul && fog_word == 0ul);
    /* TEX R0, f[TEX0], t[0]; MUL R1.xyz; MUL R1.w; MOV H0, R1 END;
     * NOP END. */
    CHECK(fp.count == 20ul);
    CHECK(fp.words[0] == 0x17009e00ul);
    CHECK(fp.words[4] == (0x02000000ul | (0x7ul << 9) | (1ul << 1) |
                          (1ul << 13)));
    CHECK(fp.words[8] == (0x02000000ul | (0x8ul << 9) | (1ul << 1) |
                          (1ul << 13)));
    CHECK(fp.words[12] == (0x01000000ul | (0xful << 9) | 0x80ul | 1ul));
    CHECK(fp.words[13] == (0x1c9c0000ul | (1ul << 2) | (0xe4ul << 9)));
    CHECK(fp.words[16] == 1ul);
    CHECK(fp.control == 0ul);

    memset(&key, 0, sizeof(key));
    key.colour_op = V9X_NV34_FFP_DIFFUSE;
    key.alpha_op = V9X_NV34_FFP_DIFFUSE;
    key.specular = 1ul;
    key.fog = 1ul;
    key.fog_colour[0] = 0x3f800000ul;
    key.fog_colour[3] = 0x3f800000ul;
    CHECK(v9x_nv34_ffp_build(&key, &fp, &fog_word, &texcoords) ==
          V9X_STATUS_OK);
    CHECK(texcoords == 0ul);
    CHECK(fog_word != 0ul && fp.words[fog_word] == 0x3f800000ul &&
          fp.words[fog_word + 1ul] == 0ul);
    /* The LRP's third source is the constant. */
    CHECK((fp.words[fog_word - 1ul] & 3ul) == 2ul);
    CHECK((fp.words[fog_word - 4ul] >> 24) == 0x1ful);
    CHECK(fp.regs == 3ul && fp.control == 1ul);

    /* Fog from texture coordinate set 7: the LRP reads input TEX7.x,
     * texcoords gains bit 7, and without specular there is no MOV of
     * the secondary colour (two registers). */
    key.specular = 0ul;
    key.fog_source = V9X_NV34_FFP_FOG_TEX7;
    CHECK(v9x_nv34_ffp_build(&key, &fp, &fog_word, &texcoords) ==
          V9X_STATUS_OK);
    CHECK(texcoords == 0x80ul);
    CHECK(((fp.words[fog_word - 4ul] >> 13) & 0xful) == 11ul);
    CHECK(((fp.words[fog_word - 3ul] >> 9) & 0xfful) == 0ul);
    CHECK(fp.regs == 2ul);

    key.alpha_op = V9X_NV34_FFP_ADD;
    CHECK(v9x_nv34_ffp_build(&key, &fp, &fog_word, &texcoords) ==
          V9X_STATUS_UNSUPPORTED);

    /* Two stages, a lightmap: stage 0 MODULATE, stage 1 MODULATE on rgb
     * and CURRENT alpha. TEX R0; MUL R1.xyz; MUL R1.w; TEX R3, unit 1;
     * MUL R1.xyz, R3, R1; MOV H0, R1 END; NOP END. */
    memset(&key, 0, sizeof(key));
    key.colour_op = V9X_NV34_FFP_MODULATE;
    key.alpha_op = V9X_NV34_FFP_MODULATE;
    key.stage1 = 1ul;
    key.stage1_colour_op = V9X_NV34_FFP_MODULATE;
    key.stage1_alpha_op = V9X_NV34_FFP_DIFFUSE;
    CHECK(v9x_nv34_ffp_build(&key, &fp, &fog_word, &texcoords) ==
          V9X_STATUS_OK);
    CHECK(texcoords == 3ul);
    CHECK(fp.count == 28ul);
    CHECK(fp.regs == 4ul);
    /* The second TEX differs from the first in its destination, its
     * unit and its input. */
    CHECK((fp.words[12] >> 24) == (fp.words[0] >> 24));
    CHECK(fp.words[12] != fp.words[0]);

    /* Stage 1 with no texture read: no TEX, texcoords 1. */
    key.stage1_colour_op = V9X_NV34_FFP_DIFFUSE;
    CHECK(v9x_nv34_ffp_build(&key, &fp, &fog_word, &texcoords) ==
          V9X_STATUS_OK);
    CHECK(texcoords == 1ul && fp.count == 20ul);

    key.stage1_alpha_op = V9X_NV34_FFP_ADD;
    CHECK(v9x_nv34_ffp_build(&key, &fp, &fog_word, &texcoords) ==
          V9X_STATUS_UNSUPPORTED);
}

/* Stencil: one method of eight words at 328h on the 3D subchannel. */
static void test_stencil(void)
{
    static struct v9x_nv34_3d_stream stream;
    struct v9x_nv34_3d_stencil stencil;

    memset(&stream, 0, sizeof(stream));
    stencil.enable = 1ul;
    stencil.write_mask = 0x1fful;
    stencil.func = V9X_NV34_3D_FUNC_EQUAL;
    stencil.ref = 0x42ul;
    stencil.read_mask = 0xfful;
    stencil.fail = V9X_NV34_3D_STENCIL_KEEP;
    stencil.zfail = V9X_NV34_3D_STENCIL_KEEP;
    stencil.zpass = V9X_NV34_3D_STENCIL_REPLACE;
    v9x_nv34_3d_build_stencil(&stream, &stencil);
    CHECK(stream.count == 9ul && stream.overflow == 0ul);
    CHECK((stream.words[0] & 0x1ffful) == 0x0328ul);
    CHECK((stream.words[0] >> 18) == 8ul);
    CHECK(stream.words[1] == 1ul && stream.words[2] == 0xfful);
    CHECK(stream.words[3] == 0x202ul && stream.words[4] == 0x42ul);
    CHECK(stream.words[8] == 0x1e01ul);
}

/* A vertex with both units' coordinates: set 0 (attribute 8, 1C80h), then
 * set 1 (attribute 9, 1C90h), then the position (1C00h), which emits it;
 * without has_tex1 no 1C90h. */
static void test_vertex_tex1(void)
{
    struct v9x_nv34_3d_stream stream;
    struct v9x_nv34_3d_vertex vertex;
    unsigned long at0;
    unsigned long at1;
    unsigned long atp;

    memset(&vertex, 0, sizeof(vertex));
    vertex.has_tex = 1ul;
    vertex.tex[0] = 0x3f000000ul;
    vertex.has_tex1 = 1ul;
    vertex.tex1[0] = 0x3e800000ul;
    vertex.tex1[1] = 0x3f400000ul;
    stream.count = 0ul;
    stream.overflow = 0ul;
    v9x_nv34_3d_build_vertex(&stream, &vertex);
    at0 = find_method(&stream, 0x1c80ul, 4ul);
    at1 = find_method(&stream, 0x1c90ul, 4ul);
    atp = find_method(&stream, 0x1c00ul, 4ul);
    CHECK(at0 != 0ul && at1 != 0ul && atp != 0ul);
    CHECK(at0 < at1 && at1 < atp);
    CHECK(stream.words[at1] == 0x3e800000ul &&
          stream.words[at1 + 1ul] == 0x3f400000ul);
    CHECK(stream_walks(&stream));

    vertex.has_tex1 = 0ul;
    stream.count = 0ul;
    v9x_nv34_3d_build_vertex(&stream, &vertex);
    CHECK(find_method(&stream, 0x1c90ul, 4ul) == 0ul);
}

unsigned int v9x_run_nv34_3d_tests(void)
{
    test_vertex_tex1();
    test_ffp();
    test_stencil();
    test_float();
    test_context();
    test_encoder();
    test_texture_depth_clear();
    test_init_32();
    test_init_16_and_refusals();
    test_program_and_rect();
    return failures;
}
