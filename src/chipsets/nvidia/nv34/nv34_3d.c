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
#define M_DEPTH_FUNC                0x0a6cul
#define M_DEPTH_WRITE_ENABLE        0x0a70ul
#define M_POLYGON_OFFSET_FACTOR     0x0a78ul
#define M_FP_REG_CONTROL            0x1450ul
#define M_FLATSHADE_FIRST           0x1454ul
#define M_POLYGON_STIPPLE_PATTERN   0x1480ul
#define M_UNK17E0                   0x17e0ul
#define M_VERTEX_BEGIN_END          0x1808ul
#define M_POLYGON_MODE_FRONT        0x1828ul
#define M_CULL_FACE_ENABLE          0x183cul
#define M_TEX_OFFSET(i)             (0x1a00ul + 0x20ul * (i))
#define M_TEX_ENABLE(i)             (0x1a0cul + 0x20ul * (i))
#define M_CLEAR_DEPTH_VALUE         0x1d8cul
#define M_CLEAR_COLOR_VALUE         0x1d90ul
#define M_CLEAR_BUFFERS             0x1d94ul
#define M_VTX_ATTR_4F(i)            (0x1c00ul + 0x10ul * (i))
#define M_FP_CONTROL                0x1d60ul
#define M_MULTISAMPLE_CONTROL       0x1d7cul
#define M_UNK1D80                   0x1d80ul
/* Unnamed on NV30 (NV40's MIPMAP_ROUNDING). Mesa's nv30_screen.c writes
 * 00100000h on pre-NV40 classes; without it no stencil op writes the
 * zeta buffer (M-28DFMK boot 46, V9XN343D /p3d /s3b0). */
#define M_UNK03B0                   0x03b0ul
#define V_UNK03B0                   0x00100000ul
#define M_COORD_CONVENTIONS         0x1d88ul
#define M_UNK1DA4                   0x1da4ul
#define M_UNK1E98                   0x1e98ul
#define M_UNK1F80                   0x1f80ul
#define M_VP_UPLOAD_INST            0x0b80ul
#define M_ENGINE                    0x1e94ul
#define M_VP_UPLOAD_FROM_ID         0x1e9cul
#define M_VP_START_FROM_ID          0x1ea0ul

/* Values. */
#define V_FLOAT_ONE                 0x3f800000ul
#define V_RT_COLOR_R5G6B5           0x00000003ul
#define V_RT_COLOR_X8R8G8B8         0x00000005ul
#define V_RT_COLOR_A8R8G8B8         0x00000008ul
#define V_RT_ZETA_Z16               0x00000020ul
#define V_RT_ZETA_Z24S8             0x00000040ul
#define V_RT_LINEAR                 0x00000100ul
#define V_COLOR_MASK_ALL            0x01010101ul
/* B, G and R, not A (COLOR_MASK bytes B G R A from bit 0). */
#define V_COLOR_MASK_RGB            0x00010101ul
#define V_BLEND_EQUATION_ADD        0x00008006ul
#define V_LOGIC_OP_COPY             0x00001503ul
#define V_SHADE_FLAT                0x00001d00ul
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
#define V9X_NV34_3D_TEX0_ATTR       8ul
/* NV10-style attribute numbering: 0 position, 1 weight, 2 normal,
 * 3 colour, 4 secondary colour, 5 fog, 8 and up texture coordinates. */
#define V9X_NV34_3D_SPECULAR_ATTR   4ul

/* Texture unit words (nv30-40_3d.xml.h, nv30_texture.c). The swizzle
 * word's low half for a format whose components land in order, as
 * nv30_sampler_view_create builds it for the 8888 formats: S0 (bits
 * 8-15, envytools TEX_SWIZZLE) is ZERO, ONE or S1 for each of A, R, G,
 * B, here S1 (2) for all; S1 (bits 0-7) picks the texel component for
 * each, W, Z, Y, X (Mesa's SWZ_SRC 0, 1, 2, 3). The first build had the
 * two bytes swapped (E4AAh): the card returned green alone, red 1 and a
 * reconstructed blue (M-28DFMK boot 23, docs\decisions\
 * 2026-12-06-nv34-3d-phase3.md). */
#define V_TEX_DMA0                  0x00000001ul
#define V_TEX_NO_BORDER             0x00000008ul
#define V_TEX_DIMS_2D               0x00000020ul
#define V_TEX_FORMAT_UNK10000       0x00010000ul
#define V_TEX_ENABLE                0x40000000ul
#define V_TEX_SWIZZLE_ARGB          0x0000aae4ul
/* No alpha: A's S0 is ONE (nv30_transfer.c uses A9E4h for these). */
#define V_TEX_SWIZZLE_XRGB          0x0000a9e4ul
#define V_TEX_MIPMAP                0x00080000ul
#define V_TEX_MAX_LOD_SHIFT         14u
#define V_TEX_LEVELS_MAX            13ul
#define V9X_NV34_3D_TEXFMT_RECT_FIRST 0x10ul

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
    if (target->depth_bytes_per_pixel != 0ul &&
        target->depth_bytes_per_pixel != 2ul &&
        target->depth_bytes_per_pixel != 4ul) {
        return 0;
    }
    /* The depth row is the width at the depth cell's size, which under a
     * 32 bpp target over Z16 is half the colour row's (V9XD32 on boot 35:
     * a Z16 pitch of 1280 refused against the colour row's 2560). */
    row_bytes = target->width * (target->depth_bytes_per_pixel != 0ul
                                     ? target->depth_bytes_per_pixel
                                     : target->bytes_per_pixel);
    if (target->depth_pitch_bytes != 0ul &&
        ((target->depth_pitch_bytes & V9X_NV34_3D_ALIGN_MASK) != 0ul ||
         target->depth_pitch_bytes > V9X_NV34_3D_PITCH_MAX ||
         target->depth_pitch_bytes < row_bytes)) {
        return 0;
    }
    row_bytes = target->width * target->bytes_per_pixel;
    return row_bytes <= target->pitch_bytes;
}

v9x_status v9x_nv34_3d_build_init(const struct v9x_nv34_3d_target *target,
                                  struct v9x_nv34_3d_stream *stream)
{
    unsigned long format;
    unsigned long depth_bytes;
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
    v9x_nv34_3d_one(stream, M_UNK03B0, V_UNK03B0);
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
    depth_bytes = target->depth_bytes_per_pixel != 0ul
                      ? target->depth_bytes_per_pixel
                      : target->bytes_per_pixel;
    format = (target->bytes_per_pixel == 2ul ? V_RT_COLOR_R5G6B5
                                             : V_RT_COLOR_A8R8G8B8) |
             (depth_bytes == 2ul ? V_RT_ZETA_Z16 : V_RT_ZETA_Z24S8) |
             V_RT_LINEAR;
    v9x_nv34_3d_one(stream, M_COLOR_MASK,
                    target->bytes_per_pixel == 2ul ? V_COLOR_MASK_ALL
                                                   : V_COLOR_MASK_RGB);
    v9x_nv34_3d_method(stream, M_RT_HORIZ, 5ul);
    v9x_nv34_3d_word(stream, target->width << 16);
    v9x_nv34_3d_word(stream, target->height << 16);
    v9x_nv34_3d_word(stream, format);
    v9x_nv34_3d_word(stream, ((target->depth_pitch_bytes != 0ul
                                   ? target->depth_pitch_bytes
                                   : target->pitch_bytes) << 16) |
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

void v9x_nv34_3d_build_shade(struct v9x_nv34_3d_stream *stream,
                             unsigned long flat)
{
    /* FLATSHADE_FIRST 1: the first vertex provokes (Mesa writes the
     * rasteriser's flatshade_first there). */
    v9x_nv34_3d_one(stream, M_FLATSHADE_FIRST, flat ? 1ul : 0ul);
    v9x_nv34_3d_one(stream, M_SHADE_MODEL,
                    flat ? V_SHADE_FLAT : V_SHADE_SMOOTH);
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
                                     unsigned long fp_control,
                                     unsigned long texcoords,
                                     struct v9x_nv34_3d_stream *stream)
{
    if (stream == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if ((program_offset & V9X_NV34_3D_PROGRAM_ALIGN) != 0ul ||
        texcoords > 0xfful) {
        return V9X_STATUS_UNSUPPORTED;
    }

    v9x_nv34_3d_one(stream, M_FP_ACTIVE_PROGRAM, program_offset | V_FP_DMA0);
    v9x_nv34_3d_one(stream, M_FP_CONTROL, fp_control);
    v9x_nv34_3d_one(stream, M_FP_REG_CONTROL, V_FP_REG_CONTROL);
    v9x_nv34_3d_one(stream, M_TEX_UNITS_ENABLE, texcoords);

    if (stream->overflow) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    return V9X_STATUS_OK;
}

/* Encoder field positions (nvfx_shader.h). */
#define FP_END                  0x00000001ul
#define FP_DST_SHIFT            1u
#define FP_DST_HALF             0x00000080ul
#define FP_MASK_SHIFT           9u
#define FP_INPUT_SHIFT          13u
#define FP_UNIT_SHIFT           17u
#define FP_OPCODE_SHIFT         24u
#define FP_SATURATE             0x80000000ul
#define FP_COND_TR_XYZW         0x1c9c0000ul /* test TR << 18, swz << 21 */
#define FP_SCALE_SHIFT          28u
#define FP_REG_TYPE_TEMP        0ul
#define FP_REG_TYPE_INPUT       1ul
#define FP_REG_TYPE_CONST       2ul
#define FP_REG_INDEX_SHIFT      2u
#define FP_REG_HALF             0x00000100ul
#define FP_REG_SWZ_SHIFT        9u
#define FP_REG_NEGATE           0x00020000ul
#define FP_REGS_MAX             32ul

void v9x_nv34_fp_init(struct v9x_nv34_fp *fp)
{
    fp->count = 0ul;
    fp->last = 0ul;
    fp->regs = 0ul;
    fp->control = 0ul;
    fp->overflow = 0ul;
}

static void v9x_nv34_fp_word(struct v9x_nv34_fp *fp, unsigned long word)
{
    if (fp->count >= V9X_NV34_FP_WORDS_MAX) {
        fp->overflow = 1ul;
        return;
    }
    fp->words[fp->count++] = word;
}

/* One source word; an input's register goes in word 0 (*input). Unused
 * sources are Mesa's NONE: input type, identity swizzle. */
static unsigned long v9x_nv34_fp_source(const struct v9x_nv34_fp_src *src,
                                        unsigned long *input)
{
    unsigned long word = (src->swizzle & 0xfful) << FP_REG_SWZ_SHIFT;

    if (src->negate) {
        word |= FP_REG_NEGATE;
    }
    switch (src->kind) {
    case V9X_NV34_FP_SRC_TEMP:
        word |= FP_REG_TYPE_TEMP | (src->index << FP_REG_INDEX_SHIFT);
        break;
    case V9X_NV34_FP_SRC_HALF:
        word |= FP_REG_TYPE_TEMP | FP_REG_HALF |
                (src->index << FP_REG_INDEX_SHIFT);
        break;
    case V9X_NV34_FP_SRC_INPUT:
        word |= FP_REG_TYPE_INPUT;
        *input = src->index;
        break;
    case V9X_NV34_FP_SRC_CONST:
        word |= FP_REG_TYPE_CONST;
        break;
    default:
        word = FP_REG_TYPE_INPUT |
               (V9X_NV34_FP_SWZ_XYZW << FP_REG_SWZ_SHIFT);
        break;
    }
    return word;
}

v9x_status v9x_nv34_fp_emit(struct v9x_nv34_fp *fp,
                            const struct v9x_nv34_fp_insn *insn)
{
    unsigned long input = 0ul;
    unsigned long inputs = 0ul;
    unsigned long constants = 0ul;
    unsigned long source[3];
    unsigned long word0;
    unsigned long full;
    unsigned long i;

    if (fp == 0 || insn == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (insn->dst >= FP_REGS_MAX * 2ul || insn->unit > 15ul ||
        insn->opcode > 0x3ful || insn->scale > 7ul) {
        return V9X_STATUS_UNSUPPORTED;
    }

    /* One input register and one constant an instruction. */
    for (i = 0ul; i < 3ul; ++i) {
        if (insn->src[i].kind == V9X_NV34_FP_SRC_INPUT) {
            if (inputs != 0ul && insn->src[i].index != input) {
                return V9X_STATUS_UNSUPPORTED;
            }
            ++inputs;
        }
        if (insn->src[i].kind == V9X_NV34_FP_SRC_CONST) {
            ++constants;
        }
        source[i] = v9x_nv34_fp_source(&insn->src[i], &input);
    }
    if (constants > 1ul) {
        return V9X_STATUS_UNSUPPORTED;
    }

    word0 = (insn->opcode << FP_OPCODE_SHIFT) |
            ((insn->mask & 0xful) << FP_MASK_SHIFT) |
            (insn->dst << FP_DST_SHIFT) |
            (input << FP_INPUT_SHIFT) |
            (insn->unit << FP_UNIT_SHIFT);
    if (insn->dst_half) {
        word0 |= FP_DST_HALF;
        full = insn->dst / 2ul + 1ul;
    } else {
        full = insn->dst + 1ul;
    }
    if (insn->saturate) {
        word0 |= FP_SATURATE;
    }
    if (full > fp->regs) {
        fp->regs = full;
    }

    fp->last = fp->count;
    v9x_nv34_fp_word(fp, word0);
    v9x_nv34_fp_word(fp, source[0] | FP_COND_TR_XYZW);
    v9x_nv34_fp_word(fp, source[1] | (insn->scale << FP_SCALE_SHIFT));
    v9x_nv34_fp_word(fp, source[2]);
    if (constants != 0ul) {
        for (i = 0ul; i < 4ul; ++i) {
            v9x_nv34_fp_word(fp, insn->constant[i]);
        }
    }

    if (fp->overflow) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    return V9X_STATUS_OK;
}

v9x_status v9x_nv34_fp_end(struct v9x_nv34_fp *fp)
{
    if (fp == 0 || fp->count == 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    fp->words[fp->last] |= FP_END;
    v9x_nv34_fp_word(fp, FP_END);
    v9x_nv34_fp_word(fp, 0ul);
    v9x_nv34_fp_word(fp, 0ul);
    v9x_nv34_fp_word(fp, 0ul);

    /* nvfx_fragprog.c: (registers - 1) / 2 on NV3x. */
    fp->control = fp->regs == 0ul ? 0ul : (fp->regs - 1ul) / 2ul;
    if (fp->overflow) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    return V9X_STATUS_OK;
}

/* nv30_draw.c's NV3x pass-through instruction: words 0 and 2 fixed, the
 * input attribute at bit 9 of word 1, the output at bit 2 of word 3, END
 * in bit 0 of word 3 on the last. */
#define VP_WORD0                0x001f38d8ul
#define VP_WORD1                0x0080001bul
#define VP_WORD2                0x0836106cul
#define VP_WORD3                0x2000f800ul
#define VP_END                  0x00000001ul
#define VP_INPUT_SHIFT          9u
#define VP_OUTPUT_SHIFT         2u
#define V_ENGINE_VP_FP          0x00000103ul

void v9x_nv34_3d_build_passthrough(struct v9x_nv34_3d_stream *stream)
{
    static const unsigned long routes[3] = {
        V9X_NV34_3D_POSITION_ATTR, V9X_NV34_3D_COLOUR_ATTR,
        V9X_NV34_3D_TEX0_ATTR
    };
    unsigned long i;

    v9x_nv34_3d_one(stream, M_VP_UPLOAD_FROM_ID, 0ul);
    for (i = 0ul; i < 3ul; ++i) {
        v9x_nv34_3d_method(stream, M_VP_UPLOAD_INST, 4ul);
        v9x_nv34_3d_word(stream, VP_WORD0);
        v9x_nv34_3d_word(stream, VP_WORD1 | (routes[i] << VP_INPUT_SHIFT));
        v9x_nv34_3d_word(stream, VP_WORD2);
        v9x_nv34_3d_word(stream, VP_WORD3 |
                                 (routes[i] << VP_OUTPUT_SHIFT) |
                                 (i == 2ul ? VP_END : 0ul));
    }
    v9x_nv34_3d_method(stream, M_VIEWPORT_TRANSLATE, 8ul);
    for (i = 0ul; i < 4ul; ++i) {
        v9x_nv34_3d_word(stream, 0ul);
    }
    for (i = 0ul; i < 4ul; ++i) {
        v9x_nv34_3d_word(stream, V_FLOAT_ONE);
    }
    v9x_nv34_3d_one(stream, M_VP_START_FROM_ID, 0ul);
    v9x_nv34_3d_one(stream, M_ENGINE, V_ENGINE_VP_FP);
}

void v9x_nv34_3d_build_begin(struct v9x_nv34_3d_stream *stream,
                             unsigned long primitive)
{
    v9x_nv34_3d_one(stream, M_VERTEX_BEGIN_END, primitive);
}

void v9x_nv34_3d_build_end(struct v9x_nv34_3d_stream *stream)
{
    v9x_nv34_3d_one(stream, M_VERTEX_BEGIN_END, V_END);
}

static void v9x_nv34_3d_four(struct v9x_nv34_3d_stream *stream,
                             unsigned long method, const unsigned long v[4])
{
    v9x_nv34_3d_method(stream, method, 4ul);
    v9x_nv34_3d_word(stream, v[0]);
    v9x_nv34_3d_word(stream, v[1]);
    v9x_nv34_3d_word(stream, v[2]);
    v9x_nv34_3d_word(stream, v[3]);
}

void v9x_nv34_3d_build_vertex(struct v9x_nv34_3d_stream *stream,
                              const struct v9x_nv34_3d_vertex *vertex)
{
    v9x_nv34_3d_four(stream, M_VTX_ATTR_4F(V9X_NV34_3D_COLOUR_ATTR),
                     vertex->colour);
    if (vertex->has_specular) {
        v9x_nv34_3d_four(stream, M_VTX_ATTR_4F(V9X_NV34_3D_SPECULAR_ATTR),
                         vertex->specular);
    }
    if (vertex->has_tex) {
        v9x_nv34_3d_four(stream, M_VTX_ATTR_4F(V9X_NV34_3D_TEX0_ATTR),
                         vertex->tex);
    }
    if (vertex->has_tex1) {
        v9x_nv34_3d_four(stream, M_VTX_ATTR_4F(V9X_NV34_FFP_TEX1_ATTR),
                         vertex->tex1);
    }
    if (vertex->has_extra && vertex->extra_attr != 0ul &&
        vertex->extra_attr < 16ul) {
        v9x_nv34_3d_four(stream, M_VTX_ATTR_4F(vertex->extra_attr),
                         vertex->extra);
    }
    v9x_nv34_3d_four(stream, M_VTX_ATTR_4F(V9X_NV34_3D_POSITION_ATTR),
                     vertex->position);
}

void v9x_nv34_3d_build_depth(struct v9x_nv34_3d_stream *stream,
                             unsigned long test, unsigned long write,
                             unsigned long func)
{
    v9x_nv34_3d_method(stream, M_DEPTH_FUNC, 3ul);
    v9x_nv34_3d_word(stream, func);
    v9x_nv34_3d_word(stream, write ? 1ul : 0ul);
    v9x_nv34_3d_word(stream, test ? 1ul : 0ul);
}

void v9x_nv34_3d_build_stencil(struct v9x_nv34_3d_stream *stream,
                               const struct v9x_nv34_3d_stencil *stencil)
{
    v9x_nv34_3d_method(stream, M_STENCIL_ENABLE(0ul), 8ul);
    v9x_nv34_3d_word(stream, stencil->enable ? 1ul : 0ul);
    v9x_nv34_3d_word(stream, stencil->write_mask & 0xfful);
    v9x_nv34_3d_word(stream, stencil->func);
    v9x_nv34_3d_word(stream, stencil->ref & 0xfful);
    v9x_nv34_3d_word(stream, stencil->read_mask & 0xfful);
    v9x_nv34_3d_word(stream, stencil->fail);
    v9x_nv34_3d_word(stream, stencil->zfail);
    v9x_nv34_3d_word(stream, stencil->zpass);
}

void v9x_nv34_3d_build_clear(struct v9x_nv34_3d_stream *stream,
                             unsigned long buffers,
                             unsigned long depth_value,
                             unsigned long colour)
{
    unsigned long i;

    for (i = 0ul; i < 2ul; ++i) {
        v9x_nv34_3d_one(stream, M_CLEAR_DEPTH_VALUE, depth_value);
        v9x_nv34_3d_one(stream, M_CLEAR_COLOR_VALUE, colour);
        v9x_nv34_3d_one(stream, M_CLEAR_BUFFERS, buffers);
    }
}

/* log2 of a power of two up to 4096, or 32 if it is not one. */
static unsigned long v9x_nv34_3d_log2(unsigned long value)
{
    unsigned long shift;

    for (shift = 0ul; shift <= 12ul; ++shift) {
        if ((1ul << shift) == value) {
            return shift;
        }
    }
    return 32ul;
}

/* Formats with no alpha: R5G6B5 and X8R8G8B8, either layout. */
static int v9x_nv34_3d_has_alpha(unsigned long format)
{
    return format != V9X_NV34_3D_TEXFMT_R5G6B5 &&
           format != V9X_NV34_3D_TEXFMT_X8R8G8B8 &&
           format != V9X_NV34_3D_TEXFMT_R5G6B5_RECT;
}

/* Mesa's swizzle2d: v's low 16 bits spread to the even bits. */
static unsigned long v9x_nv34_3d_spread(unsigned long v)
{
    v &= 0xfffful;
    v = (v | (v << 8)) & 0x00ff00fful;
    v = (v | (v << 4)) & 0x0f0f0f0ful;
    v = (v | (v << 2)) & 0x33333333ul;
    v = (v | (v << 1)) & 0x55555555ul;
    return v;
}

unsigned long v9x_nv34_3d_swizzle_index(unsigned long x, unsigned long y,
                                        unsigned long width,
                                        unsigned long height)
{
    unsigned long side = width < height ? width : height;
    unsigned long k = v9x_nv34_3d_log2(side);
    unsigned long mask;
    unsigned long index;

    if (k > 12ul) {
        return 0ul;
    }
    mask = side - 1ul;
    index = v9x_nv34_3d_spread(x & mask) |
            (v9x_nv34_3d_spread(y & mask) << 1);
    return index + ((((y >> k) * (width >> k)) + (x >> k)) << k << k);
}

static int v9x_nv34_3d_is_dxt(unsigned long format)
{
    return format == V9X_NV34_3D_TEXFMT_DXT1 ||
           format == V9X_NV34_3D_TEXFMT_DXT3 ||
           format == V9X_NV34_3D_TEXFMT_DXT5;
}

/* Bytes per texel, or per 4x4 block for DXT. */
static unsigned long v9x_nv34_3d_texel_bytes(unsigned long format)
{
    switch (format) {
    case V9X_NV34_3D_TEXFMT_A1R5G5B5:
    case V9X_NV34_3D_TEXFMT_A4R4G4B4:
    case V9X_NV34_3D_TEXFMT_R5G6B5:
    case V9X_NV34_3D_TEXFMT_R5G6B5_RECT:
        return 2ul;
    case V9X_NV34_3D_TEXFMT_DXT1:
        return 8ul;
    case V9X_NV34_3D_TEXFMT_DXT3:
    case V9X_NV34_3D_TEXFMT_DXT5:
        return 16ul;
    default:
        return 4ul;
    }
}

unsigned long v9x_nv34_3d_level_offset(unsigned long format,
                                       unsigned long width,
                                       unsigned long height,
                                       unsigned long level)
{
    unsigned long offset = 0ul;
    unsigned long bytes = v9x_nv34_3d_texel_bytes(format);
    unsigned long i;

    for (i = 0ul; i < level; ++i) {
        if (v9x_nv34_3d_is_dxt(format)) {
            offset += ((width + 3ul) / 4ul) * ((height + 3ul) / 4ul) * bytes;
        } else {
            offset += width * height * bytes;
        }
        width = width > 1ul ? width / 2ul : 1ul;
        height = height > 1ul ? height / 2ul : 1ul;
    }
    return offset;
}

v9x_status v9x_nv34_3d_build_texture(struct v9x_nv34_3d_stream *stream,
                                     unsigned long unit,
                                     const struct v9x_nv34_3d_texture *tex)
{
    unsigned long log_w;
    unsigned long log_h;
    unsigned long format;
    unsigned long levels;
    unsigned long enable;
    unsigned long pitch;
    int rect;

    if (stream == 0 || tex == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    log_w = v9x_nv34_3d_log2(tex->width);
    log_h = v9x_nv34_3d_log2(tex->height);
    levels = tex->levels == 0ul ? 1ul : tex->levels;
    rect = tex->format >= V9X_NV34_3D_TEXFMT_RECT_FIRST;
    if (unit > 7ul || log_w > 12ul || log_h > 12ul ||
        (tex->offset & V9X_NV34_3D_ALIGN_MASK) != 0ul ||
        (tex->pitch_bytes & V9X_NV34_3D_ALIGN_MASK) != 0ul ||
        tex->pitch_bytes > V9X_NV34_3D_PITCH_MAX || tex->format > 0xfful ||
        levels > V_TEX_LEVELS_MAX || (rect && levels != 1ul)) {
        return V9X_STATUS_UNSUPPORTED;
    }

    /* DMA0, no border, 2D, the format, Mesa's 10000h, the log2 sizes;
     * MIPMAP with more than one level, the last level in ENABLE's
     * MAX_LOD (nv30_fragtex_validate: max_lod << 6, the level << 8). */
    format = V_TEX_DMA0 | V_TEX_NO_BORDER | V_TEX_DIMS_2D |
             (tex->format << 8) | V_TEX_FORMAT_UNK10000 |
             (log_w << 20) | (log_h << 24);
    enable = V_TEX_ENABLE;
    if (levels > 1ul) {
        format |= V_TEX_MIPMAP;
        enable |= (levels - 1ul) << V_TEX_MAX_LOD_SHIFT;
    }
    /* RECT textures carry the pitch; swizzled and DXT ones none. */
    pitch = rect ? tex->pitch_bytes : 0ul;

    v9x_nv34_3d_method(stream, M_TEX_OFFSET(unit), 8ul);
    v9x_nv34_3d_word(stream, tex->offset);
    v9x_nv34_3d_word(stream, format);
    v9x_nv34_3d_word(stream, tex->wrap);
    v9x_nv34_3d_word(stream, enable);
    v9x_nv34_3d_word(stream, (pitch << 16) |
                             (v9x_nv34_3d_has_alpha(tex->format) ?
                              V_TEX_SWIZZLE_ARGB : V_TEX_SWIZZLE_XRGB));
    v9x_nv34_3d_word(stream, tex->filter);
    v9x_nv34_3d_word(stream, (tex->width << 16) | tex->height);
    v9x_nv34_3d_word(stream, 0ul);

    if (stream->overflow) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    return V9X_STATUS_OK;
}

void v9x_nv34_3d_build_texture_off(struct v9x_nv34_3d_stream *stream,
                                   unsigned long unit)
{
    v9x_nv34_3d_one(stream, M_TEX_ENABLE(unit), 0ul);
}

void v9x_nv34_3d_build_blend(struct v9x_nv34_3d_stream *stream,
                             unsigned long enable, unsigned long src,
                             unsigned long dst)
{
    /* ENABLE, SRC (rgb | alpha << 16), DST, COLOR, EQUATION. */
    v9x_nv34_3d_method(stream, M_BLEND_FUNC_ENABLE, 5ul);
    v9x_nv34_3d_word(stream, enable ? 1ul : 0ul);
    v9x_nv34_3d_word(stream, src | (src << 16));
    v9x_nv34_3d_word(stream, dst | (dst << 16));
    v9x_nv34_3d_word(stream, 0ul);
    v9x_nv34_3d_word(stream, V_BLEND_EQUATION_ADD);
}

void v9x_nv34_3d_build_alpha_test(struct v9x_nv34_3d_stream *stream,
                                  unsigned long enable, unsigned long func,
                                  unsigned long ref)
{
    v9x_nv34_3d_method(stream, M_ALPHA_FUNC_ENABLE, 3ul);
    v9x_nv34_3d_word(stream, enable ? 1ul : 0ul);
    v9x_nv34_3d_word(stream, func);
    v9x_nv34_3d_word(stream, ref & 0xfful);
}

/* Fixed-function program helpers: registers R0 texel, R1 result, R2
 * secondary colour. */
#define FFP_R_TEXEL             0ul
#define FFP_R_RESULT            1ul
#define FFP_R_SPECULAR          2ul
#define FFP_R_TEXEL1            3ul     /* stage 1's texel */
#define FFP_TEXCOORDS_TEX1      0x02ul
#define FFP_MASK_RGB            0x07ul  /* x y z */
#define FFP_MASK_A              0x08ul  /* w     */
#define FFP_SWZ_XXXX            0x00ul
#define FFP_TEXCOORDS_TEX7      0x80ul

static void v9x_nv34_ffp_src(struct v9x_nv34_fp_src *src, unsigned long kind,
                             unsigned long index, unsigned long swizzle)
{
    src->kind = kind;
    src->index = index;
    src->swizzle = swizzle;
    src->negate = 0ul;
}

static void v9x_nv34_ffp_clear(struct v9x_nv34_fp_insn *insn)
{
    unsigned long i;

    insn->opcode = 0ul;
    insn->dst = 0ul;
    insn->dst_half = 0ul;
    insn->mask = 0ul;
    insn->saturate = 0ul;
    insn->scale = 0ul;
    insn->unit = 0ul;
    for (i = 0ul; i < 3ul; ++i) {
        v9x_nv34_ffp_src(&insn->src[i], V9X_NV34_FP_SRC_NONE, 0ul,
                         V9X_NV34_FP_SWZ_XYZW);
    }
    for (i = 0ul; i < 4ul; ++i) {
        insn->constant[i] = 0ul;
    }
}

/*
 * One stage op into R1 under mask: arg texel in register texel, the other
 * argument (other_kind, other_index): diffuse f[COL0] for stage 0, R1
 * (CURRENT) for stage 1.
 */
static v9x_status v9x_nv34_ffp_op(struct v9x_nv34_fp *fp, unsigned long op,
                                  unsigned long mask, unsigned long texel,
                                  unsigned long other_kind,
                                  unsigned long other_index)
{
    struct v9x_nv34_fp_insn insn;

    v9x_nv34_ffp_clear(&insn);
    insn.dst = FFP_R_RESULT;
    insn.mask = mask;
    switch (op) {
    case V9X_NV34_FFP_DIFFUSE:
        if (other_kind == V9X_NV34_FP_SRC_TEMP &&
            other_index == FFP_R_RESULT) {
            return V9X_STATUS_OK;   /* CURRENT unchanged */
        }
        insn.opcode = V9X_NV34_FP_OP_MOV;
        v9x_nv34_ffp_src(&insn.src[0], other_kind, other_index,
                         V9X_NV34_FP_SWZ_XYZW);
        break;
    case V9X_NV34_FFP_TEXTURE:
        insn.opcode = V9X_NV34_FP_OP_MOV;
        v9x_nv34_ffp_src(&insn.src[0], V9X_NV34_FP_SRC_TEMP, texel,
                         V9X_NV34_FP_SWZ_XYZW);
        break;
    case V9X_NV34_FFP_MODULATE:
    case V9X_NV34_FFP_MODULATE2X:
        insn.opcode = V9X_NV34_FP_OP_MUL;
        v9x_nv34_ffp_src(&insn.src[0], V9X_NV34_FP_SRC_TEMP, texel,
                         V9X_NV34_FP_SWZ_XYZW);
        v9x_nv34_ffp_src(&insn.src[1], other_kind, other_index,
                         V9X_NV34_FP_SWZ_XYZW);
        if (op == V9X_NV34_FFP_MODULATE2X) {
            v9x_status status = v9x_nv34_fp_emit(fp, &insn);

            if (status != V9X_STATUS_OK) {
                return status;
            }
            /* Doubled by an add: the result-scale code 1 (2X) Mesa
             * defines left the product as it was on the card (boot 23). */
            v9x_nv34_ffp_clear(&insn);
            insn.opcode = V9X_NV34_FP_OP_ADD;
            insn.dst = FFP_R_RESULT;
            insn.mask = mask;
            insn.saturate = 1ul;
            v9x_nv34_ffp_src(&insn.src[0], V9X_NV34_FP_SRC_TEMP,
                             FFP_R_RESULT, V9X_NV34_FP_SWZ_XYZW);
            v9x_nv34_ffp_src(&insn.src[1], V9X_NV34_FP_SRC_TEMP,
                             FFP_R_RESULT, V9X_NV34_FP_SWZ_XYZW);
        }
        break;
    case V9X_NV34_FFP_ADD:
        insn.opcode = V9X_NV34_FP_OP_ADD;
        insn.saturate = 1ul;
        v9x_nv34_ffp_src(&insn.src[0], V9X_NV34_FP_SRC_TEMP, texel,
                         V9X_NV34_FP_SWZ_XYZW);
        v9x_nv34_ffp_src(&insn.src[1], other_kind, other_index,
                         V9X_NV34_FP_SWZ_XYZW);
        break;
    case V9X_NV34_FFP_BLEND_TEXTURE_ALPHA:
        /* LRP: texel.a * texel + (1 - texel.a) * other. */
        insn.opcode = V9X_NV34_FP_OP_LRP;
        v9x_nv34_ffp_src(&insn.src[0], V9X_NV34_FP_SRC_TEMP, texel,
                         V9X_NV34_FP_SWZ_WWWW);
        v9x_nv34_ffp_src(&insn.src[1], V9X_NV34_FP_SRC_TEMP, texel,
                         V9X_NV34_FP_SWZ_XYZW);
        v9x_nv34_ffp_src(&insn.src[2], other_kind, other_index,
                         V9X_NV34_FP_SWZ_XYZW);
        break;
    default:
        return V9X_STATUS_UNSUPPORTED;
    }
    return v9x_nv34_fp_emit(fp, &insn);
}

static int v9x_nv34_ffp_reads_texture(unsigned long op)
{
    return op != V9X_NV34_FFP_DIFFUSE;
}

v9x_status v9x_nv34_ffp_build(const struct v9x_nv34_ffp_key *key,
                              struct v9x_nv34_fp *fp,
                              unsigned long *fog_word,
                              unsigned long *texcoords)
{
    struct v9x_nv34_fp_insn insn;
    unsigned long i;
    int texture;
    v9x_status status;

    if (key == 0 || fp == 0 || fog_word == 0 || texcoords == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (key->colour_op > V9X_NV34_FFP_BLEND_TEXTURE_ALPHA ||
        (key->alpha_op != V9X_NV34_FFP_DIFFUSE &&
         key->alpha_op != V9X_NV34_FFP_TEXTURE &&
         key->alpha_op != V9X_NV34_FFP_MODULATE)) {
        return V9X_STATUS_UNSUPPORTED;
    }
    if (key->stage1 &&
        (key->stage1_colour_op > V9X_NV34_FFP_BLEND_TEXTURE_ALPHA ||
         (key->stage1_alpha_op != V9X_NV34_FFP_DIFFUSE &&
          key->stage1_alpha_op != V9X_NV34_FFP_TEXTURE &&
          key->stage1_alpha_op != V9X_NV34_FFP_MODULATE))) {
        return V9X_STATUS_UNSUPPORTED;
    }

    if (key->fog && key->fog_source > V9X_NV34_FFP_FOG_TEX7) {
        return V9X_STATUS_UNSUPPORTED;
    }

    v9x_nv34_fp_init(fp);
    *fog_word = 0ul;
    texture = v9x_nv34_ffp_reads_texture(key->colour_op) ||
              v9x_nv34_ffp_reads_texture(key->alpha_op);
    *texcoords = texture ? 1ul : 0ul;
    if (key->fog && key->fog_source == V9X_NV34_FFP_FOG_TEX7) {
        *texcoords |= FFP_TEXCOORDS_TEX7;
    }

    if (texture) {
        v9x_nv34_ffp_clear(&insn);
        insn.opcode = V9X_NV34_FP_OP_TEX;
        insn.dst = FFP_R_TEXEL;
        insn.mask = V9X_NV34_FP_MASK_XYZW;
        v9x_nv34_ffp_src(&insn.src[0], V9X_NV34_FP_SRC_INPUT,
                         V9X_NV34_FP_IN_TEX(0ul), V9X_NV34_FP_SWZ_XYZW);
        status = v9x_nv34_fp_emit(fp, &insn);
        if (status != V9X_STATUS_OK) {
            return status;
        }
    }
    status = v9x_nv34_ffp_op(fp, key->colour_op, FFP_MASK_RGB, FFP_R_TEXEL,
                             V9X_NV34_FP_SRC_INPUT, V9X_NV34_FP_IN_COL0);
    if (status == V9X_STATUS_OK) {
        status = v9x_nv34_ffp_op(fp, key->alpha_op, FFP_MASK_A, FFP_R_TEXEL,
                                 V9X_NV34_FP_SRC_INPUT, V9X_NV34_FP_IN_COL0);
    }
    if (status != V9X_STATUS_OK) {
        return status;
    }

    /* Stage 1: unit 1's texel, then its ops on CURRENT (R1). */
    if (key->stage1) {
        if (v9x_nv34_ffp_reads_texture(key->stage1_colour_op) ||
            v9x_nv34_ffp_reads_texture(key->stage1_alpha_op)) {
            *texcoords |= FFP_TEXCOORDS_TEX1;
            v9x_nv34_ffp_clear(&insn);
            insn.opcode = V9X_NV34_FP_OP_TEX;
            insn.dst = FFP_R_TEXEL1;
            insn.mask = V9X_NV34_FP_MASK_XYZW;
            insn.unit = 1ul;
            v9x_nv34_ffp_src(&insn.src[0], V9X_NV34_FP_SRC_INPUT,
                             V9X_NV34_FP_IN_TEX(1ul), V9X_NV34_FP_SWZ_XYZW);
            status = v9x_nv34_fp_emit(fp, &insn);
        }
        if (status == V9X_STATUS_OK) {
            status = v9x_nv34_ffp_op(fp, key->stage1_colour_op, FFP_MASK_RGB,
                                     FFP_R_TEXEL1, V9X_NV34_FP_SRC_TEMP,
                                     FFP_R_RESULT);
        }
        if (status == V9X_STATUS_OK) {
            status = v9x_nv34_ffp_op(fp, key->stage1_alpha_op, FFP_MASK_A,
                                     FFP_R_TEXEL1, V9X_NV34_FP_SRC_TEMP,
                                     FFP_R_RESULT);
        }
        if (status != V9X_STATUS_OK) {
            return status;
        }
    }

    /* The secondary colour to a temporary: one input an instruction. */
    if (key->specular ||
        (key->fog && key->fog_source == V9X_NV34_FFP_FOG_SPECULAR_ALPHA)) {
        v9x_nv34_ffp_clear(&insn);
        insn.opcode = V9X_NV34_FP_OP_MOV;
        insn.dst = FFP_R_SPECULAR;
        insn.mask = V9X_NV34_FP_MASK_XYZW;
        v9x_nv34_ffp_src(&insn.src[0], V9X_NV34_FP_SRC_INPUT,
                         V9X_NV34_FP_IN_COL1, V9X_NV34_FP_SWZ_XYZW);
        status = v9x_nv34_fp_emit(fp, &insn);
    }
    if (status == V9X_STATUS_OK && key->specular) {
        v9x_nv34_ffp_clear(&insn);
        insn.opcode = V9X_NV34_FP_OP_ADD;
        insn.dst = FFP_R_RESULT;
        insn.mask = FFP_MASK_RGB;
        insn.saturate = 1ul;
        v9x_nv34_ffp_src(&insn.src[0], V9X_NV34_FP_SRC_TEMP, FFP_R_RESULT,
                         V9X_NV34_FP_SWZ_XYZW);
        v9x_nv34_ffp_src(&insn.src[1], V9X_NV34_FP_SRC_TEMP, FFP_R_SPECULAR,
                         V9X_NV34_FP_SWZ_XYZW);
        status = v9x_nv34_fp_emit(fp, &insn);
    }
    if (status == V9X_STATUS_OK && key->fog) {
        /* LRP: f * result + (1 - f) * fog colour, f in specular alpha. */
        v9x_nv34_ffp_clear(&insn);
        insn.opcode = V9X_NV34_FP_OP_LRP;
        insn.dst = FFP_R_RESULT;
        insn.mask = FFP_MASK_RGB;
        if (key->fog_source == V9X_NV34_FFP_FOG_FOGC) {
            v9x_nv34_ffp_src(&insn.src[0], V9X_NV34_FP_SRC_INPUT,
                             V9X_NV34_FP_IN_FOGC, FFP_SWZ_XXXX);
        } else if (key->fog_source == V9X_NV34_FFP_FOG_TEX7) {
            v9x_nv34_ffp_src(&insn.src[0], V9X_NV34_FP_SRC_INPUT,
                             V9X_NV34_FP_IN_TEX(7ul), FFP_SWZ_XXXX);
        } else {
            v9x_nv34_ffp_src(&insn.src[0], V9X_NV34_FP_SRC_TEMP,
                             FFP_R_SPECULAR, V9X_NV34_FP_SWZ_WWWW);
        }
        v9x_nv34_ffp_src(&insn.src[1], V9X_NV34_FP_SRC_TEMP, FFP_R_RESULT,
                         V9X_NV34_FP_SWZ_XYZW);
        v9x_nv34_ffp_src(&insn.src[2], V9X_NV34_FP_SRC_CONST, 0ul,
                         V9X_NV34_FP_SWZ_XYZW);
        for (i = 0ul; i < 4ul; ++i) {
            insn.constant[i] = key->fog_colour[i];
        }
        *fog_word = fp->count + 4ul;
        status = v9x_nv34_fp_emit(fp, &insn);
    }
    if (status != V9X_STATUS_OK) {
        return status;
    }

    v9x_nv34_ffp_clear(&insn);
    insn.opcode = V9X_NV34_FP_OP_MOV;
    insn.dst = 0ul;
    insn.dst_half = 1ul;
    insn.mask = V9X_NV34_FP_MASK_XYZW;
    v9x_nv34_ffp_src(&insn.src[0], V9X_NV34_FP_SRC_TEMP, FFP_R_RESULT,
                     V9X_NV34_FP_SWZ_XYZW);
    status = v9x_nv34_fp_emit(fp, &insn);
    if (status != V9X_STATUS_OK) {
        return status;
    }
    return v9x_nv34_fp_end(fp);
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
