/*
 * NVIDIA GeForce FX 5200 (NV34) 3D engine, class 0697h (NV34_3D): the
 * objects it needs and the push-buffer words that set it up and draw.
 *
 * Pure policy, no I/O, as nv34_2d.h is. Phases 1 and 2 of
 * docs\plans\nvidia-nv34-3d.md: the probe V9XN343D (tools\diag\
 * nv34_3d_win32.c) applies these on the driver's live channel; the HAL's
 * Direct3D back end will later. Every method and value is what nouveau
 * sends (Mesa nv30 aef7195d, xf86-video-nouveau 4ee596fb, cloned under
 * build\external\nv34\), not a datasheet; NVIDIA published none.
 *
 * The 3D object goes on subchannel 7, which the 2D opening binds to the
 * image-from-CPU object nothing draws through (nv34_2d.c); each 3D batch
 * binds it and the batch ends by binding the 2D object back.
 */
#ifndef VELOCITY9X_NV34_3D_H
#define VELOCITY9X_NV34_3D_H

#include "velocity9x/status.h"

/*
 * Handles and instances beside the 2D bring-up's (nv34_2d.c: handles
 * 80000010h-17h in RAMHT slots 0-7, objects at instance 12000h-1209Fh).
 * xf86-video-nv's RAMHT hash of 80000010h + i on channel 0 is i (the
 * 9-bit fold of the handle), so these land in slots 8 and 9. The RAMHT
 * context word (nouveau fifo\nv04.c nv04_eobj_ramht_add) is valid bit 31,
 * channel at 24, engine at 16 (1 graph, 0 for a DMA object) and the
 * instance in 16-byte units.
 */
#define V9X_NV34_3D_HANDLE          0x80000018ul
#define V9X_NV34_3D_VRAM_HANDLE     0x80000019ul
#define V9X_NV34_3D_RAMHT_SLOT      8ul
#define V9X_NV34_3D_VRAM_RAMHT_SLOT 9ul
/* The 3D object: 16 bytes after the push buffer's DMA object, class word
 * then three zero words (gr\nv04.c nv04_gr_object_bind). */
#define V9X_NV34_3D_INSTANCE        0x0120a0ul
#define V9X_NV34_3D_CLASS           0x00000697ul
#define V9X_NV34_3D_CONTEXT         0x8001120aul
/*
 * A whole-memory DMA object of class 3Dh (NV_DMA_IN_MEMORY) for the 3D
 * DMA slots, at instance 120B0h, as nouveau's nv04_dmaobj_bind writes
 * one (dma\usernv04.c): class | 3000h (video memory), the length, then
 * the base | 2 (read-write) twice. The 2D bring-up's object at 12000h
 * has the same words but class 0 (xf86-video-nv's 00003000h); its handle
 * in the 3D slots trapped on M-28DFMK (DATA_ERROR on data 1200h once
 * nouveau's PGRAPH debug values were in place, docs\decisions\
 * 2026-12-06-nv34-3d-setup-traps.md).
 */
#define V9X_NV34_3D_DMA_INSTANCE    0x0120b0ul
#define V9X_NV34_3D_DMA_WORD0       0x0000303dul
#define V9X_NV34_3D_DMA_WORD2       0x00000002ul
#define V9X_NV34_3D_VRAM_CONTEXT    0x8000120bul
/* The handle subchannel 7 goes back to: the 2D image-from-CPU object. */
#define V9X_NV34_3D_2D_HANDLE       0x80000017ul

/* Push-buffer words a stream may hold. */
#define V9X_NV34_3D_STREAM_MAX      1024u

struct v9x_nv34_3d_stream {
    unsigned long words[V9X_NV34_3D_STREAM_MAX];
    unsigned long count;
    /* Set when a write did not fit; the stream is then unusable. */
    unsigned long overflow;
};

/*
 * A linear render target in video memory. bytes_per_pixel 2 (R5G6B5,
 * with Z16 if depth_offset is non-zero) or 4 (X8R8G8B8, with Z24S8).
 * Offsets and pitches are multiples of 64 bytes (Mesa rounds the
 * offsets down to 64, nv30_state_validate.c). The depth buffer's pitch is
 * depth_pitch_bytes, or the colour buffer's when that is 0 (RT_PITCH
 * takes the two in its halves, rnndb nv30-40_3d.xml). Width and height at
 * most 4096.
 *
 * depth_bytes_per_pixel is the depth buffer's cell, 2 (Z16) or 4 (Z24S8),
 * or 0 for the colour buffer's: a 32 bpp target over Z16 is what
 * Direct3D applications ask for (V9XD32 does), a pair Mesa never draws
 * and nobody here has measured yet.
 *
 * At 32 bpp the colour is written as A8R8G8B8 with alpha masked out of
 * the colour write, so the top byte keeps what it held: X8R8G8B8 wrote
 * FFh there whatever the program's alpha (phase 3), and V9XD32 requires
 * the cleared 00.
 */
struct v9x_nv34_3d_target {
    unsigned long colour_offset;
    unsigned long depth_offset;
    unsigned long pitch_bytes;
    unsigned long bytes_per_pixel;
    unsigned long width;
    unsigned long height;
    unsigned long depth_pitch_bytes;
    unsigned long depth_bytes_per_pixel;
};

/* Flat (the first vertex's colours, Direct3D's rule) or smooth shading;
 * the init leaves smooth. */
void v9x_nv34_3d_build_shade(struct v9x_nv34_3d_stream *stream,
                             unsigned long flat);

/*
 * Binds the 3D object on subchannel 7, names video memory in its DMA
 * slots, sets the state nouveau's X driver and Mesa set before a first
 * draw (blending, depth, stencil, alpha test, culling, logic op and
 * dither off; identity matrices; a viewport of the target) and the
 * render target. Leaves subchannel 7 on the 3D object.
 */
v9x_status v9x_nv34_3d_build_init(const struct v9x_nv34_3d_target *target,
                                  struct v9x_nv34_3d_stream *stream);

/* Binds subchannel 7 to the 3D object (the first words of the init) and
 * back to the 2D object. */
void v9x_nv34_3d_build_bind(struct v9x_nv34_3d_stream *stream);
void v9x_nv34_3d_build_unbind(struct v9x_nv34_3d_stream *stream);

/*
 * The fragment program that writes the interpolated diffuse colour
 * (MOV H0, f[COL0]), four instructions of four words with Mesa's
 * trailing NOP+END (nvfx_fragprog.c). Programs live in video memory at
 * a 256-byte-aligned offset (the X driver's spacing); words are written
 * as they are on a little-endian host.
 */
#define V9X_NV34_3D_FP_COLOUR_WORDS 8u
extern const unsigned long v9x_nv34_3d_fp_colour[V9X_NV34_3D_FP_COLOUR_WORDS];

/* Selects the fragment program at program_offset in video memory
 * (FP_ACTIVE_PROGRAM, FP_CONTROL, FP_REG_CONTROL, TEX_UNITS_ENABLE, as
 * Mesa's nv30_fragprog_validate sends them). fp_control is the
 * encoder's v9x_nv34_fp.control; texcoords the bitmask of texture
 * coordinate sets it reads. Re-send after rewriting the program: the
 * engine does not re-read it otherwise (nv30_fragprog.c). */
v9x_status v9x_nv34_3d_build_program(unsigned long program_offset,
                                     unsigned long fp_control,
                                     unsigned long texcoords,
                                     struct v9x_nv34_3d_stream *stream);

/*
 * Fragment program encoder (Mesa nvfx_shader.h, nvfx_fragprog.c). An
 * instruction is four words; a constant source puts its four words
 * right after the instruction that reads it. One input register and one
 * constant per instruction. Registers: temporaries R0-R31 (full) or H
 * (half; H2i and H2i+1 share Ri); the colour output is H0.
 */
#define V9X_NV34_FP_WORDS_MAX       256u

#define V9X_NV34_FP_OP_MOV          0x01ul
#define V9X_NV34_FP_OP_MUL          0x02ul
#define V9X_NV34_FP_OP_ADD          0x03ul
#define V9X_NV34_FP_OP_MAD          0x04ul
#define V9X_NV34_FP_OP_DP3          0x05ul
#define V9X_NV34_FP_OP_MIN          0x08ul
#define V9X_NV34_FP_OP_MAX          0x09ul
#define V9X_NV34_FP_OP_TEX          0x17ul
#define V9X_NV34_FP_OP_TXP          0x18ul
#define V9X_NV34_FP_OP_LRP          0x1ful

/* Source kinds. */
#define V9X_NV34_FP_SRC_NONE        0ul
#define V9X_NV34_FP_SRC_TEMP        1ul
#define V9X_NV34_FP_SRC_HALF        2ul
#define V9X_NV34_FP_SRC_INPUT       3ul
#define V9X_NV34_FP_SRC_CONST       4ul

/* Inputs (NVFX_FP_OP_INPUT_SRC). */
#define V9X_NV34_FP_IN_COL0         1ul
#define V9X_NV34_FP_IN_COL1         2ul
#define V9X_NV34_FP_IN_FOGC         3ul
#define V9X_NV34_FP_IN_TEX(n)       (4ul + (n))

/* Swizzles: x | y << 2 | z << 4 | w << 6. */
#define V9X_NV34_FP_SWZ_XYZW        0xe4ul
#define V9X_NV34_FP_SWZ_WWWW        0xfful
#define V9X_NV34_FP_MASK_XYZW       0x0ful

struct v9x_nv34_fp_src {
    unsigned long kind;
    unsigned long index;     /* register, or input for SRC_INPUT */
    unsigned long swizzle;
    unsigned long negate;
};

struct v9x_nv34_fp_insn {
    unsigned long opcode;
    unsigned long dst;       /* register index */
    unsigned long dst_half;  /* 1: H register */
    unsigned long mask;
    unsigned long saturate;
    unsigned long scale;     /* result scale code, 0 none */
    unsigned long unit;      /* texture unit, for TEX and TXP */
    struct v9x_nv34_fp_src src[3];
    unsigned long constant[4];
};

struct v9x_nv34_fp {
    unsigned long words[V9X_NV34_FP_WORDS_MAX];
    unsigned long count;
    unsigned long last;      /* index of the last instruction's word 0 */
    unsigned long regs;      /* full registers written */
    unsigned long control;   /* FP_CONTROL, set by v9x_nv34_fp_end */
    unsigned long overflow;
};

void v9x_nv34_fp_init(struct v9x_nv34_fp *fp);
v9x_status v9x_nv34_fp_emit(struct v9x_nv34_fp *fp,
                            const struct v9x_nv34_fp_insn *insn);
/* Marks the last instruction END and appends Mesa's NOP+END. */
v9x_status v9x_nv34_fp_end(struct v9x_nv34_fp *fp);

/*
 * One vertex by immediate attributes: colour (attribute 3), the first
 * texture coordinate set (attribute 8) if has_tex, then position
 * (attribute 0, which emits the vertex). Every value is IEEE float bits.
 */
struct v9x_nv34_3d_vertex {
    unsigned long position[4];
    unsigned long colour[4];
    unsigned long tex[4];
    unsigned long has_tex;
    /* The secondary colour (attribute 4), D3D's specular with the table
     * fog factor in its alpha (d3d_fog.h), sent if has_specular. */
    unsigned long specular[4];
    unsigned long has_specular;
    /* One more attribute, sent if has_extra: the fog factor's carrier
     * (V9X_NV34_FFP_FOG_ATTR or _TEX7_ATTR). */
    unsigned long extra[4];
    unsigned long extra_attr;
    unsigned long has_extra;
    /* Texture coordinate set 1 (attribute 9, V9X_NV34_FFP_TEX1_ATTR) for
     * a second stage, sent if has_tex1, after set 0. */
    unsigned long tex1[4];
    unsigned long has_tex1;
};

/* Blending: src and dst are GL factor codes (0 zero, 1 one, 302h source
 * alpha, 303h one minus source alpha, ...), the same for colour and alpha;
 * equation FUNC_ADD. Alpha test: func as DEPTH_FUNC's codes, ref 0..255. */
#define V9X_NV34_3D_BLEND_ZERO          0x0000ul
#define V9X_NV34_3D_BLEND_ONE           0x0001ul
#define V9X_NV34_3D_BLEND_SRC_ALPHA     0x0302ul
#define V9X_NV34_3D_BLEND_INV_SRC_ALPHA 0x0303ul
#define V9X_NV34_3D_FUNC_GREATER        0x00000204ul
void v9x_nv34_3d_build_blend(struct v9x_nv34_3d_stream *stream,
                             unsigned long enable, unsigned long src,
                             unsigned long dst);
void v9x_nv34_3d_build_alpha_test(struct v9x_nv34_3d_stream *stream,
                                  unsigned long enable, unsigned long func,
                                  unsigned long ref);

/*
 * The fixed-function fragment program for one texture stage, as D3D's
 * stage 0 with specular and table fog after it. Colour op and alpha op
 * as below; specular adds the secondary colour's rgb (saturated); fog
 * blends towards fog_colour by the secondary colour's alpha (D3D's fog
 * factor: 1 no fog). The fog colour is a constant inside the program:
 * *fog_word is the index of its first word (red, green, blue, alpha as
 * IEEE floats), to patch when it changes, or 0 with no fog.
 */
#define V9X_NV34_FFP_DIFFUSE            0ul  /* SELECTARG1 diffuse  */
#define V9X_NV34_FFP_TEXTURE            1ul  /* SELECTARG1 texture  */
#define V9X_NV34_FFP_MODULATE           2ul
#define V9X_NV34_FFP_MODULATE2X         3ul
#define V9X_NV34_FFP_ADD                4ul
#define V9X_NV34_FFP_BLEND_TEXTURE_ALPHA 5ul

/*
 * Where the fog factor comes from. The secondary colour's alpha, where
 * D3D keeps it, reads 1.0 in the program on the fixed-function vertex
 * path (M-28DFMK boot 23, docs\decisions\2026-12-06-nv34-3d-phase3.md),
 * so the factor is sent in another attribute's x: the fog coordinate
 * (attribute 5, input FOGC) or texture coordinate set 7 (attribute 15,
 * input TEX7, texcoords bit 7).
 */
#define V9X_NV34_FFP_FOG_SPECULAR_ALPHA 0ul
#define V9X_NV34_FFP_FOG_FOGC           1ul
#define V9X_NV34_FFP_FOG_TEX7           2ul
#define V9X_NV34_FFP_FOG_ATTR           5ul
#define V9X_NV34_FFP_TEX7_ATTR          15ul

/*
 * A second stage, D3D's stage 1, when stage1 is non-zero: the same ops on
 * texture unit 1 (texture coordinate set 1, attribute 9), with stage 0's
 * result (D3D's CURRENT) where stage 0 has diffuse. DIFFUSE there means
 * CURRENT unchanged. It runs before specular and fog, as D3D's stages do.
 */
#define V9X_NV34_FFP_TEX1_ATTR          9ul

struct v9x_nv34_ffp_key {
    unsigned long colour_op;
    unsigned long alpha_op;    /* DIFFUSE, TEXTURE or MODULATE */
    unsigned long specular;
    unsigned long fog;
    unsigned long fog_source;
    unsigned long fog_colour[4];
    unsigned long stage1;           /* 0: one stage */
    unsigned long stage1_colour_op;
    unsigned long stage1_alpha_op;  /* DIFFUSE, TEXTURE or MODULATE */
};

v9x_status v9x_nv34_ffp_build(const struct v9x_nv34_ffp_key *key,
                              struct v9x_nv34_fp *fp,
                              unsigned long *fog_word,
                              unsigned long *texcoords);

/*
 * Mesa's pass-through vertex program for vertices already in window
 * coordinates (nv30_draw.c nv30_render_validate, the NV3x words): one
 * instruction copying each input attribute to its output - position 0,
 * colour 3, texture coordinate set 0 at 8 - uploaded at slot 0 and
 * started there, with ENGINE 103h and the viewport at translate 0,
 * scale 1. The fixed-function path (identity matrices) draws colour
 * and position correctly but sends texture coordinates through state
 * nothing here sets (M-28DFMK boot 23: every row of a texture came out
 * one colour across).
 */
void v9x_nv34_3d_build_passthrough(struct v9x_nv34_3d_stream *stream);

#define V9X_NV34_3D_PRIM_TRIANGLES  0x00000005ul
void v9x_nv34_3d_build_begin(struct v9x_nv34_3d_stream *stream,
                             unsigned long primitive);
void v9x_nv34_3d_build_vertex(struct v9x_nv34_3d_stream *stream,
                              const struct v9x_nv34_3d_vertex *vertex);
void v9x_nv34_3d_build_end(struct v9x_nv34_3d_stream *stream);

/* Depth test and write; func is the GL-style code (200h never .. 207h
 * always, nv30-40_3d.xml.h DEPTH_FUNC). */
#define V9X_NV34_3D_DEPTH_LESS      0x00000201ul
#define V9X_NV34_3D_DEPTH_ALWAYS    0x00000207ul
void v9x_nv34_3d_build_depth(struct v9x_nv34_3d_stream *stream,
                             unsigned long test, unsigned long write,
                             unsigned long func);

/*
 * Front-face stencil (nv30-40_3d.xml.h STENCIL(0), Mesa nv30_state.c):
 * enable, write mask, func (the depth codes), ref, read mask, then the
 * fail, depth-fail and pass ops as GL enums. Sent all eight in one method
 * even when disabled: Mesa writes the write mask as FFh then, and a clear
 * that names stencil left the stencil byte alone (boot 23) while the
 * mask was the init's.
 */
#define V9X_NV34_3D_STENCIL_KEEP      0x00001e00ul
#define V9X_NV34_3D_STENCIL_ZERO      0x00000000ul
#define V9X_NV34_3D_STENCIL_REPLACE   0x00001e01ul
#define V9X_NV34_3D_STENCIL_INCR      0x00001e02ul
#define V9X_NV34_3D_STENCIL_DECR      0x00001e03ul
#define V9X_NV34_3D_STENCIL_INVERT    0x0000150aul
#define V9X_NV34_3D_STENCIL_INCR_WRAP 0x00008507ul
#define V9X_NV34_3D_STENCIL_DECR_WRAP 0x00008508ul
#define V9X_NV34_3D_FUNC_EQUAL        0x00000202ul
#define V9X_NV34_3D_FUNC_NOTEQUAL     0x00000205ul

struct v9x_nv34_3d_stencil {
    unsigned long enable;
    unsigned long write_mask;
    unsigned long func;
    unsigned long ref;
    unsigned long read_mask;
    unsigned long fail;
    unsigned long zfail;
    unsigned long zpass;
};

void v9x_nv34_3d_build_stencil(struct v9x_nv34_3d_stream *stream,
                               const struct v9x_nv34_3d_stencil *stencil);

/* Clears the buffers named (1 depth, 2 stencil, F0h colour) inside the
 * scissor, to depth_value (Z24 << 8 | stencil, or Z16) and colour. Sent
 * twice, as Mesa's nv30_clear does on NV3x ("fixes clears sometimes not
 * clearing"). */
#define V9X_NV34_3D_CLEAR_DEPTH     0x00000001ul
#define V9X_NV34_3D_CLEAR_STENCIL   0x00000002ul
#define V9X_NV34_3D_CLEAR_COLOUR    0x000000f0ul
void v9x_nv34_3d_build_clear(struct v9x_nv34_3d_stream *stream,
                             unsigned long buffers,
                             unsigned long depth_value,
                             unsigned long colour);

/*
 * One texture unit's eight words (TEX_OFFSET .. TEX_BORDER_COLOR), as
 * nv30_fragtex_validate sends them. A RECT texture (format codes 10h and
 * up) is linear with unnormalised coordinates and its pitch in the
 * swizzle word; Mesa still puts the log2 sizes in the format word.
 */
#define V9X_NV34_3D_TEXFMT_A1R5G5B5      0x02ul
#define V9X_NV34_3D_TEXFMT_A4R4G4B4      0x04ul
#define V9X_NV34_3D_TEXFMT_R5G6B5        0x05ul
#define V9X_NV34_3D_TEXFMT_A8R8G8B8      0x06ul
#define V9X_NV34_3D_TEXFMT_X8R8G8B8      0x07ul
#define V9X_NV34_3D_TEXFMT_DXT1          0x0cul
#define V9X_NV34_3D_TEXFMT_DXT3          0x0eul
#define V9X_NV34_3D_TEXFMT_DXT5          0x0ful
#define V9X_NV34_3D_TEXFMT_A8R8G8B8_RECT 0x12ul
#define V9X_NV34_3D_TEXFMT_R5G6B5_RECT   0x11ul
#define V9X_NV34_3D_WRAP_CLAMP_EDGE  0x00030303ul
#define V9X_NV34_3D_WRAP_REPEAT      0x00010101ul
#define V9X_NV34_3D_FILTER_NEAREST   0x01012000ul
/* MIN and MAG LINEAR (nv30-40_3d.xml.h TEX_FILTER_MIN/MAG codes 2). */
#define V9X_NV34_3D_FILTER_LINEAR    0x02022000ul
/* TEX_WRAP's per-axis codes, in bits 0, 8 and 16 for s, t, r. */
#define V9X_NV34_3D_WRAP_CODE_REPEAT        1ul
#define V9X_NV34_3D_WRAP_CODE_MIRROR        2ul
#define V9X_NV34_3D_WRAP_CODE_CLAMP_EDGE    3ul
#define V9X_NV34_3D_WRAP_CODE_CLAMP_BORDER  4ul
/* MIN NEAREST_MIPMAP_NEAREST, MAG NEAREST. */
#define V9X_NV34_3D_FILTER_NEAREST_MIP_NEAREST 0x01032000ul
/*
 * A texture. Codes under 10h are swizzled (DXT linear in 4x4 blocks),
 * power-of-two, normalised coordinates, levels packed one after another
 * (v9x_nv34_3d_level_offset); 10h and up are RECT (one level, pitch).
 * levels counts mip levels, 1 for none.
 */
struct v9x_nv34_3d_texture {
    unsigned long offset;
    unsigned long format;    /* TEXFMT code */
    unsigned long width;     /* powers of two */
    unsigned long height;
    unsigned long pitch_bytes;
    unsigned long wrap;
    unsigned long filter;
    unsigned long levels;
};

/*
 * The swizzled layout (Mesa nv30_transfer.c swizzle2d_ptr): x and y
 * interleaved bit by bit, x first, inside square tiles the size of the
 * smaller side, the tiles in rows. Returns the texel's index from the
 * level's start. Bytes per texel (2 or 4) multiply it.
 */
unsigned long v9x_nv34_3d_swizzle_index(unsigned long x, unsigned long y,
                                        unsigned long width,
                                        unsigned long height);
/*
 * A level's byte offset from the texture's start: the sizes of the
 * levels before it, each side halved down to 1 (nv30_miptree_create, no
 * padding). bytes is bytes per texel, or for DXT (format given) the
 * block size per 4x4 block.
 */
unsigned long v9x_nv34_3d_level_offset(unsigned long format,
                                       unsigned long width,
                                       unsigned long height,
                                       unsigned long level);
v9x_status v9x_nv34_3d_build_texture(struct v9x_nv34_3d_stream *stream,
                                     unsigned long unit,
                                     const struct v9x_nv34_3d_texture *tex);
void v9x_nv34_3d_build_texture_off(struct v9x_nv34_3d_stream *stream,
                                   unsigned long unit);

/*
 * A rectangle of one colour as two triangles, by immediate attributes:
 * colour (attribute 3) then position (attribute 0, which emits the
 * vertex), as floats. Corners are pixel edges; with identity matrices,
 * viewport scale 1 and translate 0 (the X driver's setup) positions are
 * window pixels. colour holds the IEEE bits of red, green, blue, alpha.
 */
v9x_status v9x_nv34_3d_build_rect(unsigned long left, unsigned long top,
                                  unsigned long right, unsigned long bottom,
                                  const unsigned long colour[4],
                                  struct v9x_nv34_3d_stream *stream);

/*
 * The PGRAPH context image nouveau gives a new NV34 channel
 * (gr\nv34.c nv34_gr_chan_new, Linux d14d00a5): 46DCh bytes, zero but
 * for the words below, channel 0. Loaded through CTX_POINTER (400784h,
 * the instance >> 4) and CTX_XFER (400788h, 1 load, 2 save) as
 * gr\nv20.c's chan_fini saves one. v9x_nv34_3d_context_value returns
 * the word at a byte offset; offsets past the image or not 4-aligned
 * read 0.
 */
#define V9X_NV34_3D_CONTEXT_BYTES   0x46dcul
#define V9X_NV34_3D_CTX_POINTER     0x400784ul
#define V9X_NV34_3D_CTX_XFER        0x400788ul
#define V9X_NV34_3D_CTX_XFER_LOAD   0x00000001ul
#define V9X_NV34_3D_CTX_XFER_SAVE   0x00000002ul
unsigned long v9x_nv34_3d_context_value(unsigned long offset);

/* The IEEE single-precision bits of a whole number of magnitude below
 * 2^24, without floating point (the probe links no C runtime). */
unsigned long v9x_nv34_3d_float(long value);

#endif
