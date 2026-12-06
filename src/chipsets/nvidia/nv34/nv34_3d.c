/*
 * NVIDIA GeForce FX 5200 (NV34) 3D engine streams (nv34_3d.h).
 *
 * Methods and values from nouveau: xf86-video-nouveau's
 * NVAccelInitNV30TCL (src\nv30_exa.c, commit 4ee596fb), Mesa's
 * nv30_screen_create and nv30_fragprog_validate (src\gallium\drivers\
 * nouveau\nv30, commit aef7195d); method offsets from Mesa's
 * nv30-40_3d.xml.h. Where the two differ the choice is noted.
 */
#include "velocity9x/nv34_3d.h"

/* Subchannel 7, as nv34_2d.c's tags carry their subchannel. */
#define V9X_NV34_3D_SUBCHANNEL      0x0000e000ul
#define V9X_NV34_3D_COUNT_SHIFT     18u
#define V9X_NV34_3D_COUNT_MAX       2047ul

/* Methods (nv30-40_3d.xml.h). */
#define M_OBJECT                    0x0000ul
#define M_DMA_TEXTURE0              0x0184ul
#define M_DMA_UNK1AC                0x01acul
#define M_DMA_COLOR0                0x0194ul
#define M_DMA_VTXBUF0               0x019cul
#define M_DMA_UNK1B0                0x01b0ul
#define M_RT_HORIZ                  0x0200ul
#define M_ZETA_OFFSET               0x0214ul
#define M_RT_ENABLE                 0x0220ul
#define M_TEX_UNITS_ENABLE          0x023cul
#define M_VIEWPORT_TX_ORIGIN        0x02b8ul
#define M_VIEWPORT_CLIP_HORIZ(i)    (0x02c0ul + 8ul * (i))
#define M_DITHER_ENABLE             0x0300ul
#define M_ALPHA_FUNC_ENABLE         0x0304ul
#define M_BLEND_FUNC_ENABLE         0x0310ul
#define M_COLOR_MASK                0x0324ul
#define M_STENCIL_ENABLE(i)         (0x0328ul + 0x20ul * (i))
#define M_SHADE_MODEL               0x0368ul
#define M_COLOR_LOGIC_OP_ENABLE     0x0374ul
#define M_DEPTH_RANGE_NEAR          0x0394ul
#define M_MODELVIEW_MATRIX          0x0480ul
#define M_PROJECTION_MATRIX         0x0680ul
#define M_SCISSOR_HORIZ             0x08c0ul
#define M_FP_ACTIVE_PROGRAM         0x08e4ul
#define M_RC_ENABLE                 0x08fcul
#define M_VIEWPORT_HORIZ            0x0a00ul
#define M_VIEWPORT_TRANSLATE        0x0a20ul
#define M_DEPTH_WRITE_ENABLE        0x0a70ul
#define M_POLYGON_OFFSET_FACTOR     0x0a78ul
#define M_FP_REG_CONTROL            0x1450ul
#define M_FLATSHADE_FIRST           0x1454ul
#define M_POLYGON_STIPPLE_PATTERN   0x1480ul
#define M_UNK17E0                   0x17e0ul
#define M_VERTEX_BEGIN_END          0x1808ul
#define M_POLYGON_MODE_FRONT        0x1828ul
#define M_CULL_FACE_ENABLE          0x183cul
#define M_TEX_ENABLE(i)             (0x1a0cul + 0x20ul * (i))
#define M_VTX_ATTR_4F(i)            (0x1c00ul + 0x10ul * (i))
#define M_FP_CONTROL                0x1d60ul
#define M_MULTISAMPLE_CONTROL       0x1d7cul
#define M_UNK1D80                   0x1d80ul
#define M_COORD_CONVENTIONS         0x1d88ul
#define M_UNK1DA4                   0x1da4ul
#define M_UNK1E98                   0x1e98ul
#define M_UNK1F80                   0x1f80ul

/* Values. */
#define V_FLOAT_ONE                 0x3f800000ul
#define V_RT_COLOR_R5G6B5           0x00000003ul
#define V_RT_COLOR_X8R8G8B8         0x00000005ul
#define V_RT_ZETA_Z16               0x00000020ul
#define V_RT_ZETA_Z24S8             0x00000040ul
#define V_RT_LINEAR                 0x00000100ul
#define V_COLOR_MASK_ALL            0x01010101ul
#define V_BLEND_EQUATION_ADD        0x00008006ul
#define V_LOGIC_OP_COPY             0x00001503ul
#define V_SHADE_SMOOTH              0x00001d01ul
#define V_POLYGON_FILL              0x00001b02ul
#define V_MULTISAMPLE_OFF           0xffff0000ul
#define V_ORIGIN_INVERTED           0x00001000ul
#define V_FP_DMA0                   0x00000001ul
/* Mesa's nv30_fragprog_validate on NV3x; the X driver's composite uses
 * 0001000Fh with register combiners, its init 00030004h. */
#define V_FP_REG_CONTROL            0x00010004ul
#define V_BEGIN_TRIANGLES           0x00000005ul
#define V_END                       0x00000000ul
#define V_STIPPLE_SOLID             0xfffffffful
#define V_STIPPLE_WORDS             32ul

#define V9X_NV34_3D_ALIGN_MASK      0x3ful
#define V9X_NV34_3D_PROGRAM_ALIGN   0xfful
#define V9X_NV34_3D_SIZE_MAX        4096ul
#define V9X_NV34_3D_PITCH_MAX       0xfffful
#define V9X_NV34_3D_COLOUR_ATTR     3ul
#define V9X_NV34_3D_POSITION_ATTR   0ul

/*
 * MOV H0, f[COL0], then NOP with END (nvfx_shader.h): word 0 is the
 * opcode (01h at bit 24), input COL0 (1 at bit 13), write mask xyzw
 * (bits 9-12), half-precision output register 0 (bit 7) and END (bit 0);
 * word 1 is source 0, an input with swizzle xyzw and the condition test
 * TR with swizzle xyzw, as every unconditional instruction carries; words
 * 2 and 3 are unused temporaries. Output H0 is the colour (Mesa's
 * emit_dst doubles the index and sets the half bit for output 0).
 */
const unsigned long v9x_nv34_3d_fp_colour[V9X_NV34_3D_FP_COLOUR_WORDS] = {
    0x01003e81ul, 0x1c9dc801ul, 0x0001c800ul, 0x0001c800ul,
    0x00000001ul, 0x00000000ul, 0x00000000ul, 0x00000000ul
};

static void v9x_nv34_3d_word(struct v9x_nv34_3d_stream *stream,
                             unsigned long word)
{
    if (stream->count >= V9X_NV34_3D_STREAM_MAX) {
        stream->overflow = 1ul;
        return;
    }
    stream->words[stream->count++] = word;
}

static void v9x_nv34_3d_method(struct v9x_nv34_3d_stream *stream,
                               unsigned long method, unsigned long count)
{
    v9x_nv34_3d_word(stream, (count << V9X_NV34_3D_COUNT_SHIFT) |
                             V9X_NV34_3D_SUBCHANNEL | method);
}

static void v9x_nv34_3d_one(struct v9x_nv34_3d_stream *stream,
                            unsigned long method, unsigned long value)
{
    v9x_nv34_3d_method(stream, method, 1ul);
    v9x_nv34_3d_word(stream, value);
}

static void v9x_nv34_3d_two(struct v9x_nv34_3d_stream *stream,
                            unsigned long method, unsigned long first,
                            unsigned long second)
{
    v9x_nv34_3d_method(stream, method, 2ul);
    v9x_nv34_3d_word(stream, first);
    v9x_nv34_3d_word(stream, second);
}

static void v9x_nv34_3d_identity(struct v9x_nv34_3d_stream *stream,
                                 unsigned long method)
{
    unsigned long i;

    v9x_nv34_3d_method(stream, method, 16ul);
    for (i = 0ul; i < 16ul; ++i) {
        v9x_nv34_3d_word(stream, (i % 5ul) == 0ul ? V_FLOAT_ONE : 0ul);
    }
}

/* nv34_gr_chan_new's single words, byte offset and value. */
struct v9x_nv34_3d_ctx_word {
    unsigned long offset;
    unsigned long value;
};

static const struct v9x_nv34_3d_ctx_word v9x_nv34_3d_ctx_words[] = {
    { 0x0028ul, 0x00000001ul },  /* 1 | channel << 24, channel 0 */
    { 0x040cul, 0x01000101ul },
    { 0x0420ul, 0x00000111ul },
    { 0x0424ul, 0x00000060ul },
    { 0x0440ul, 0x00000080ul },
    { 0x0444ul, 0xffff0000ul },
    { 0x0448ul, 0x00000001ul },
    { 0x045cul, 0x44400000ul },
    { 0x0480ul, 0xffff0000ul },
    { 0x04e0ul, 0x00011100ul },
    { 0x0544ul, 0x4b7ffffful },
    { 0x057cul, 0x00000080ul },
    { 0x0580ul, 0x30201000ul },
    { 0x0584ul, 0x70605040ul },
    { 0x0588ul, 0xb8a89888ul },
    { 0x058cul, 0xf8e8d8c8ul },
    { 0x05a0ul, 0xb0000000ul },
    { 0x0850ul, 0x00040000ul },
    { 0x0854ul, 0x00010000ul },
    { 0x2ae0ul, 0x3f800000ul },
    { 0x2e9cul, 0x3f800000ul },
    { 0x2eb0ul, 0x3f800000ul },
    { 0x2edcul, 0x40000000ul },
    { 0x2ee0ul, 0x3f800000ul },
    { 0x2ee4ul, 0x3f000000ul },
    { 0x2eecul, 0x40000000ul },
    { 0x2ef0ul, 0x3f800000ul },
    { 0x2ef8ul, 0xbf800000ul },
    { 0x2f00ul, 0xbf800000ul }
};

/* Its loops: every word from first to before limit holds value. */
struct v9x_nv34_3d_ctx_run {
    unsigned long first;
    unsigned long limit;
    unsigned long value;
};

static const struct v9x_nv34_3d_ctx_run v9x_nv34_3d_ctx_runs[] = {
    { 0x04d4ul, 0x04dcul, 0x0fff0000ul },
    { 0x04fcul, 0x053cul, 0x07ff0000ul },
    { 0x05f0ul, 0x0630ul, 0x00010588ul },
    { 0x0630ul, 0x0670ul, 0x00030303ul },
    { 0x06b0ul, 0x06f0ul, 0x0008aae4ul },
    { 0x06f0ul, 0x0730ul, 0x01012000ul },
    { 0x0730ul, 0x0770ul, 0x00080008ul },
    { 0x0858ul, 0x0868ul, 0x00040004ul },
    { 0x274cul, 0x275cul, 0x0000fffful }
};

/* And its strided loop: for i = 15ACh to 271Ch inclusive, step 16, three
 * words at i, i + 4 and i + 8. */
#define V9X_NV34_3D_CTX_STRIDE_FIRST 0x15acul
#define V9X_NV34_3D_CTX_STRIDE_LAST  0x271cul
#define V9X_NV34_3D_CTX_STRIDE       16ul

static const unsigned long v9x_nv34_3d_ctx_stride_values[3] = {
    0x10700ff9ul, 0x0436086cul, 0x000c001bul
};

unsigned long v9x_nv34_3d_context_value(unsigned long offset)
{
    unsigned long i;
    unsigned long within;

    if ((offset & 3ul) != 0ul || offset >= V9X_NV34_3D_CONTEXT_BYTES) {
        return 0ul;
    }
    for (i = 0ul; i < sizeof(v9x_nv34_3d_ctx_words) /
                      sizeof(v9x_nv34_3d_ctx_words[0]); ++i) {
        if (v9x_nv34_3d_ctx_words[i].offset == offset) {
            return v9x_nv34_3d_ctx_words[i].value;
        }
    }
    for (i = 0ul; i < sizeof(v9x_nv34_3d_ctx_runs) /
                      sizeof(v9x_nv34_3d_ctx_runs[0]); ++i) {
        if (offset >= v9x_nv34_3d_ctx_runs[i].first &&
            offset < v9x_nv34_3d_ctx_runs[i].limit) {
            return v9x_nv34_3d_ctx_runs[i].value;
        }
    }
    if (offset >= V9X_NV34_3D_CTX_STRIDE_FIRST &&
        offset < V9X_NV34_3D_CTX_STRIDE_LAST + 12ul) {
        within = (offset - V9X_NV34_3D_CTX_STRIDE_FIRST) %
                 V9X_NV34_3D_CTX_STRIDE;
        if (within < 12ul) {
            return v9x_nv34_3d_ctx_stride_values[within / 4ul];
        }
    }
    return 0ul;
}

unsigned long v9x_nv34_3d_float(long value)
{
    unsigned long magnitude;
    unsigned long sign = 0ul;
    unsigned long exponent = 150ul;

    if (value == 0l) {
        return 0ul;
    }
    if (value < 0l) {
        sign = 0x80000000ul;
        magnitude = (unsigned long)(-value);
    } else {
        magnitude = (unsigned long)value;
    }

    /* Normalise so bit 23 is the leading one; exact below 2^24. */
    while (magnitude < 0x00800000ul) {
        magnitude <<= 1;
        --exponent;
    }
    return sign | (exponent << 23) | (magnitude & 0x007ffffful);
}

static int v9x_nv34_3d_target_ok(const struct v9x_nv34_3d_target *target)
{
    unsigned long row_bytes;

    if (target->bytes_per_pixel != 2ul && target->bytes_per_pixel != 4ul) {
        return 0;
    }
    if (target->width == 0ul || target->width > V9X_NV34_3D_SIZE_MAX ||
        target->height == 0ul || target->height > V9X_NV34_3D_SIZE_MAX) {
        return 0;
    }
    if ((target->colour_offset & V9X_NV34_3D_ALIGN_MASK) != 0ul ||
        (target->depth_offset & V9X_NV34_3D_ALIGN_MASK) != 0ul ||
        (target->pitch_bytes & V9X_NV34_3D_ALIGN_MASK) != 0ul ||
        target->pitch_bytes > V9X_NV34_3D_PITCH_MAX) {
        return 0;
    }
    row_bytes = target->width * target->bytes_per_pixel;
    return row_bytes <= target->pitch_bytes;
}

v9x_status v9x_nv34_3d_build_init(const struct v9x_nv34_3d_target *target,
                                  struct v9x_nv34_3d_stream *stream)
{
    unsigned long format;
    unsigned long i;

    if (target == 0 || stream == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (!v9x_nv34_3d_target_ok(target)) {
        return V9X_STATUS_UNSUPPORTED;
    }

    v9x_nv34_3d_build_bind(stream);

    /* DMA slots, the X driver's set: texture A and B and colour 1, the
     * two unknown slots, colour 0 and zeta, all video memory (it points
     * texture B at the GART, which a PCI card without AGP lacks). Mesa
     * also names the notifier, fence and query objects; nothing here
     * asks for a notify, fence or query, so they stay unset. Vertex
     * buffers A and B as well, for the arrays the HAL will use. */
    v9x_nv34_3d_method(stream, M_DMA_TEXTURE0, 3ul);
    v9x_nv34_3d_word(stream, V9X_NV34_3D_VRAM_HANDLE);
    v9x_nv34_3d_word(stream, V9X_NV34_3D_VRAM_HANDLE);
    v9x_nv34_3d_word(stream, V9X_NV34_3D_VRAM_HANDLE);
    v9x_nv34_3d_one(stream, M_DMA_UNK1AC, V9X_NV34_3D_VRAM_HANDLE);
    v9x_nv34_3d_two(stream, M_DMA_COLOR0, V9X_NV34_3D_VRAM_HANDLE,
                    V9X_NV34_3D_VRAM_HANDLE);
    v9x_nv34_3d_two(stream, M_DMA_VTXBUF0, V9X_NV34_3D_VRAM_HANDLE,
                    V9X_NV34_3D_VRAM_HANDLE);
    v9x_nv34_3d_one(stream, M_DMA_UNK1B0, V9X_NV34_3D_VRAM_HANDLE);

    for (i = 1ul; i < 8ul; ++i) {
        v9x_nv34_3d_two(stream, M_VIEWPORT_CLIP_HORIZ(i), 0ul, 0ul);
    }
    v9x_nv34_3d_one(stream, M_RT_ENABLE, 1ul);
    /* The X driver's NV40_3D MIPMAP_ROUNDING (1FD8h) is left out: an
     * NV40 method, not in the NV30 list. So are its FLIP_SET_READ
     * writes, which arm the flip semaphores nothing here uses. */
    v9x_nv34_3d_one(stream, M_FLATSHADE_FIRST, 0ul);
    v9x_nv34_3d_one(stream, M_UNK1D80, 3ul);
    v9x_nv34_3d_one(stream, M_FP_REG_CONTROL, V_FP_REG_CONTROL);
    v9x_nv34_3d_one(stream, M_UNK1E98, 0ul);
    v9x_nv34_3d_method(stream, M_UNK17E0, 3ul);
    v9x_nv34_3d_word(stream, 0ul);
    v9x_nv34_3d_word(stream, 0ul);
    v9x_nv34_3d_word(stream, V_FLOAT_ONE);
    v9x_nv34_3d_method(stream, M_UNK1F80, 16ul);
    for (i = 0ul; i < 16ul; ++i) {
        v9x_nv34_3d_word(stream, i == 8ul ? 0x0000fffful : 0ul);
    }
    v9x_nv34_3d_one(stream, M_MULTISAMPLE_CONTROL, V_MULTISAMPLE_OFF);

    v9x_nv34_3d_one(stream, M_STENCIL_ENABLE(0ul), 0ul);
    v9x_nv34_3d_one(stream, M_STENCIL_ENABLE(1ul), 0ul);
    v9x_nv34_3d_one(stream, M_ALPHA_FUNC_ENABLE, 0ul);
    v9x_nv34_3d_two(stream, M_DEPTH_WRITE_ENABLE, 0ul, 0ul);
    v9x_nv34_3d_one(stream, M_COLOR_MASK, V_COLOR_MASK_ALL);
    v9x_nv34_3d_one(stream, M_CULL_FACE_ENABLE, 0ul);
    v9x_nv34_3d_method(stream, M_BLEND_FUNC_ENABLE, 5ul);
    v9x_nv34_3d_word(stream, 0ul);
    v9x_nv34_3d_word(stream, 0ul);
    v9x_nv34_3d_word(stream, 0ul);
    v9x_nv34_3d_word(stream, 0ul);
    v9x_nv34_3d_word(stream, V_BLEND_EQUATION_ADD);
    v9x_nv34_3d_two(stream, M_COLOR_LOGIC_OP_ENABLE, 0ul, V_LOGIC_OP_COPY);
    /* The X driver dithers; off here, so a probe's pixels are exact. */
    v9x_nv34_3d_one(stream, M_DITHER_ENABLE, 0ul);
    v9x_nv34_3d_one(stream, M_SHADE_MODEL, V_SHADE_SMOOTH);
    v9x_nv34_3d_two(stream, M_POLYGON_OFFSET_FACTOR, 0ul, 0ul);
    v9x_nv34_3d_two(stream, M_POLYGON_MODE_FRONT, V_POLYGON_FILL,
                    V_POLYGON_FILL);
    for (i = 0ul; i < 4ul; ++i) {
        v9x_nv34_3d_one(stream, M_TEX_ENABLE(i), 0ul);
    }
    v9x_nv34_3d_method(stream, M_POLYGON_STIPPLE_PATTERN, V_STIPPLE_WORDS);
    for (i = 0ul; i < V_STIPPLE_WORDS; ++i) {
        v9x_nv34_3d_word(stream, V_STIPPLE_SOLID);
    }
    v9x_nv34_3d_two(stream, M_DEPTH_RANGE_NEAR, 0ul, V_FLOAT_ONE);
    /* Mesa turns the NV20 register combiners off, so the fragment
     * program's output is the colour. */
    v9x_nv34_3d_one(stream, M_RC_ENABLE, 0ul);

    /* The render target (the X driver's order; Mesa's 1DA4h first). */
    v9x_nv34_3d_one(stream, M_UNK1DA4, 0ul);
    if (target->bytes_per_pixel == 2ul) {
        format = V_RT_COLOR_R5G6B5 | V_RT_ZETA_Z16 | V_RT_LINEAR;
    } else {
        format = V_RT_COLOR_X8R8G8B8 | V_RT_ZETA_Z24S8 | V_RT_LINEAR;
    }
    v9x_nv34_3d_method(stream, M_RT_HORIZ, 5ul);
    v9x_nv34_3d_word(stream, target->width << 16);
    v9x_nv34_3d_word(stream, target->height << 16);
    v9x_nv34_3d_word(stream, format);
    v9x_nv34_3d_word(stream, (target->pitch_bytes << 16) |
                             target->pitch_bytes);
    v9x_nv34_3d_word(stream, target->colour_offset);
    v9x_nv34_3d_one(stream, M_ZETA_OFFSET, target->depth_offset);
    v9x_nv34_3d_one(stream, M_VIEWPORT_TX_ORIGIN, 0ul);
    v9x_nv34_3d_two(stream, M_VIEWPORT_HORIZ, target->width << 16,
                    target->height << 16);
    v9x_nv34_3d_two(stream, M_VIEWPORT_CLIP_HORIZ(0ul),
                    (target->width - 1ul) << 16,
                    (target->height - 1ul) << 16);
    v9x_nv34_3d_two(stream, M_SCISSOR_HORIZ, target->width << 16,
                    target->height << 16);
    /* Mesa: the fragment program's origin convention with the target's
     * height; the X driver writes 1200h. */
    v9x_nv34_3d_one(stream, M_COORD_CONVENTIONS,
                    V_ORIGIN_INVERTED | target->height);

    /* Translate 0, scale 1 (the X driver writes 0 for scale w). */
    v9x_nv34_3d_method(stream, M_VIEWPORT_TRANSLATE, 8ul);
    for (i = 0ul; i < 4ul; ++i) {
        v9x_nv34_3d_word(stream, 0ul);
    }
    v9x_nv34_3d_word(stream, V_FLOAT_ONE);
    v9x_nv34_3d_word(stream, V_FLOAT_ONE);
    v9x_nv34_3d_word(stream, V_FLOAT_ONE);
    v9x_nv34_3d_word(stream, 0ul);
    v9x_nv34_3d_identity(stream, M_MODELVIEW_MATRIX);
    v9x_nv34_3d_identity(stream, M_PROJECTION_MATRIX);

    if (stream->overflow) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    return V9X_STATUS_OK;
}

void v9x_nv34_3d_build_bind(struct v9x_nv34_3d_stream *stream)
{
    v9x_nv34_3d_one(stream, M_OBJECT, V9X_NV34_3D_HANDLE);
}

void v9x_nv34_3d_build_unbind(struct v9x_nv34_3d_stream *stream)
{
    v9x_nv34_3d_one(stream, M_OBJECT, V9X_NV34_3D_2D_HANDLE);
}

v9x_status v9x_nv34_3d_build_program(unsigned long program_offset,
                                     struct v9x_nv34_3d_stream *stream)
{
    if (stream == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if ((program_offset & V9X_NV34_3D_PROGRAM_ALIGN) != 0ul) {
        return V9X_STATUS_UNSUPPORTED;
    }

    v9x_nv34_3d_one(stream, M_FP_ACTIVE_PROGRAM, program_offset | V_FP_DMA0);
    /* (registers used - 1) / 2 for one register. */
    v9x_nv34_3d_one(stream, M_FP_CONTROL, 0ul);
    v9x_nv34_3d_one(stream, M_FP_REG_CONTROL, V_FP_REG_CONTROL);
    v9x_nv34_3d_one(stream, M_TEX_UNITS_ENABLE, 0ul);

    if (stream->overflow) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    return V9X_STATUS_OK;
}

static void v9x_nv34_3d_vertex(struct v9x_nv34_3d_stream *stream,
                               unsigned long x, unsigned long y,
                               const unsigned long colour[4])
{
    v9x_nv34_3d_method(stream, M_VTX_ATTR_4F(V9X_NV34_3D_COLOUR_ATTR), 4ul);
    v9x_nv34_3d_word(stream, colour[0]);
    v9x_nv34_3d_word(stream, colour[1]);
    v9x_nv34_3d_word(stream, colour[2]);
    v9x_nv34_3d_word(stream, colour[3]);
    v9x_nv34_3d_method(stream, M_VTX_ATTR_4F(V9X_NV34_3D_POSITION_ATTR), 4ul);
    v9x_nv34_3d_word(stream, v9x_nv34_3d_float((long)x));
    v9x_nv34_3d_word(stream, v9x_nv34_3d_float((long)y));
    v9x_nv34_3d_word(stream, 0ul);
    v9x_nv34_3d_word(stream, V_FLOAT_ONE);
}

v9x_status v9x_nv34_3d_build_rect(unsigned long left, unsigned long top,
                                  unsigned long right, unsigned long bottom,
                                  const unsigned long colour[4],
                                  struct v9x_nv34_3d_stream *stream)
{
    if (colour == 0 || stream == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (left >= right || top >= bottom || right > V9X_NV34_3D_SIZE_MAX ||
        bottom > V9X_NV34_3D_SIZE_MAX) {
        return V9X_STATUS_UNSUPPORTED;
    }

    v9x_nv34_3d_one(stream, M_VERTEX_BEGIN_END, V_BEGIN_TRIANGLES);
    v9x_nv34_3d_vertex(stream, left, top, colour);
    v9x_nv34_3d_vertex(stream, right, top, colour);
    v9x_nv34_3d_vertex(stream, left, bottom, colour);
    v9x_nv34_3d_vertex(stream, right, top, colour);
    v9x_nv34_3d_vertex(stream, right, bottom, colour);
    v9x_nv34_3d_vertex(stream, left, bottom, colour);
    v9x_nv34_3d_one(stream, M_VERTEX_BEGIN_END, V_END);

    if (stream->overflow) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    return V9X_STATUS_OK;
}
