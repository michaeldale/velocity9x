/*
 * NVIDIA GeForce FX 5200 (NV34) 2D engine: the bring-up, solid fill and
 * screen copy, as register writes, instance-memory words and push-buffer
 * dwords.
 *
 * Pure policy, no I/O. The engine module (engines\eng_nv34.c) applies the
 * bring-up through BAR0 and writes the push words into a buffer in video
 * memory. Everything here is what the Phase 4 write probe
 * (tools\diag\nv34_2d_win32.c) ran on M-28DFMK, exact at 8, 16 and 32 bpp
 * (docs\decisions\2026-12-06-nv34-2d-engine-writes.md): xf86-video-nv's
 * NVLoadStateExt engine half for NV_ARCH_30 (nv_hw.c, commit 8234bcee),
 * one DMA channel, and NVResetGraphics's push-buffer opening. The one
 * departure is where the push buffer sits: xf86-video-nv puts it at the
 * top of video memory, this driver at a reserve the chip's row names
 * (nv34_hw16.c, below instance memory); the DMA object's base names
 * either.
 */
#ifndef VELOCITY9X_NV34_2D_H
#define VELOCITY9X_NV34_2D_H

#include "velocity9x/status.h"

/*
 * The 16-bit driver links the fill and copy builders, and the header,
 * into a code segment of their own (NV34CODE in the nvidia manifest), as
 * nv50_chan.h's are, to keep _TEXT under its budget: every call in is far
 * there. The bring-up is the HAL's alone and is not compiled into the
 * 16-bit driver.
 */
#if defined(__WATCOMC__) && defined(_M_I86)
#define V9X_NV34_16BIT 1
#define V9X_NV34_FAR __far
#else
#define V9X_NV34_16BIT 0
#define V9X_NV34_FAR
#endif

/* BAR0 registers. */
#define V9X_NV34_PMC_ENABLE         0x000200ul
#define V9X_NV34_PFIFO_RAMHT        0x002210ul
#define V9X_NV34_CACHE1_PUSH1       0x003204ul
#define V9X_NV34_CACHE1_DMA_INST    0x00322cul
#define V9X_NV34_PGRAPH_STATUS      0x400700ul
#define V9X_NV34_USER_PUT           0x800040ul
#define V9X_NV34_USER_GET           0x800044ul

/* PMC_ENABLE's PFIFO (bit 8) and PGRAPH (bit 12) (envytools pmc.rst). */
#define V9X_NV34_ENABLE_ENGINES     0x00001100ul

/* What the bring-up leaves, for the check that it still holds: RAMHT at
 * instance 10000h with search 128, channel 0 in DMA mode, the push
 * buffer's DMA object at instance 1209h (nv_hw.c 1391, 1397, 1400). */
#define V9X_NV34_RAMHT_VALUE        0x03000100ul
#define V9X_NV34_PUSH1_VALUE        0x00000100ul
#define V9X_NV34_DMA_INST_VALUE     0x00001209ul

/* PRAMIN: instance memory at BAR0 + 700000h (nouveau instmem\nv04.c);
 * xf86-video-nv's tables start at instance 10000h. */
#define V9X_NV34_PRAMIN             0x700000ul
#define V9X_NV34_RAMHT_INSTANCE     0x010000ul
/* The first RAMHT word, handle 80000010h. */
#define V9X_NV34_RAMHT_FIRST        0x80000010ul
/* The push buffer's DMA object, instance 12090h: class word, limit, base. */
#define V9X_NV34_PUSH_DMA_INSTANCE  0x012090ul
#define V9X_NV34_PUSH_DMA_CLASS     0x00003002ul

/* The push buffer: 32 KiB (the DMA object's limit 7FFFh), its first eight
 * dwords zero (nv_xaa.c SKIPS, the race with buffers in video memory),
 * then eight subchannel binds. */
#define V9X_NV34_PUSH_BYTES         0x00008000ul
#define V9X_NV34_PUSH_DWORDS        (V9X_NV34_PUSH_BYTES / 4ul)
#define V9X_NV34_PUSH_SKIPS         8ul
/* The reserve the push buffer lives in, where the row puts it (below
 * instance memory): 64 KiB, so the buffer starts 64 KiB aligned. */
#define V9X_NV34_RESERVE_BYTES      0x00010000ul
/* A jump to offset 0 (nv_xaa.c NVDmaWait). */
#define V9X_NV34_PUSH_JUMP_0        0x20000000ul

/* Kinds of bring-up step. */
#define V9X_NV34_STEP_WRITE         1ul /* offset = value                  */
#define V9X_NV34_STEP_COPY          2ul /* offset = BAR0[value]             */
#define V9X_NV34_STEP_MODIFY        3ul /* offset = offset & value | mask   */
#define V9X_NV34_STEP_PRAMIN        4ul /* instance offset = value          */

struct v9x_nv34_step {
    unsigned long kind;
    unsigned long offset;
    unsigned long value;
    unsigned long mask;
};

/* The bring-up's step count is fixed by nv_hw.c; the opening's dword
 * count is the skips, the binds and the defaults. */
#define V9X_NV34_SETUP_MAX          224u
#define V9X_NV34_OPENING_MAX        48u

struct v9x_nv34_setup {
    struct v9x_nv34_step steps[V9X_NV34_SETUP_MAX];
    unsigned long step_count;
    /* Push-buffer dwords from offset 0, the skips included. */
    unsigned long opening[V9X_NV34_OPENING_MAX];
    unsigned long opening_count;
};

/*
 * The bring-up for a card of vram_bytes (128 MiB measured; the tile limits
 * and the whole-memory DMA object name it) with the push buffer at video
 * memory offset push_offset. push_offset must be 4 KiB aligned and the
 * buffer inside vram_bytes.
 */
v9x_status v9x_nv34_build_setup(unsigned long vram_bytes,
                                unsigned long push_offset,
                                struct v9x_nv34_setup *setup);

/* One operation's push dwords: at most 83, a raster operation with a
 * 32 bpp colour pattern (v9x_nv34_build_rop). */
#define V9X_NV34_OP_MAX             96u

struct v9x_nv34_op {
    unsigned long words[V9X_NV34_OP_MAX];
    unsigned long count;
};

/*
 * Solid fill through the GDI rectangle object into a surface at
 * target_offset. bytes_per_pixel 1, 2 or 4. The surface's offset and pitch
 * must be multiples of 64 bytes: the probe ran pitch 1024 at offset 8 MiB,
 * the engine's own alignment rule was not looked up or measured, and 64
 * is a guess on the safe side; anything else goes to the CPU. limit_bytes
 * bounds the rectangle's last byte (the heap's end).
 */
struct v9x_nv34_fill {
    unsigned long limit_bytes;
    unsigned long target_offset;
    unsigned long pitch_bytes;
    unsigned long bytes_per_pixel;
    unsigned long left;
    unsigned long top;
    unsigned long width;
    unsigned long height;
    unsigned long color;
};

v9x_status V9X_NV34_FAR v9x_nv34_build_fill(const struct v9x_nv34_fill *fill,
                                            struct v9x_nv34_op *op);

/*
 * Screen copy through the blit object. Source and destination may be
 * different surfaces with their own pitches. Rectangles that overlap
 * within one surface (same offset and pitch) are the engine's, measured
 * exact in every direction; overlap between surfaces that differ in
 * offset or pitch was not measured and is refused, for the CPU.
 */
struct v9x_nv34_copy {
    unsigned long limit_bytes;
    unsigned long source_offset;
    unsigned long source_pitch_bytes;
    unsigned long destination_offset;
    unsigned long destination_pitch_bytes;
    unsigned long bytes_per_pixel;
    unsigned long source_left;
    unsigned long source_top;
    unsigned long destination_left;
    unsigned long destination_top;
    unsigned long width;
    unsigned long height;
};

v9x_status V9X_NV34_FAR v9x_nv34_build_copy(const struct v9x_nv34_copy *copy,
                                            struct v9x_nv34_op *op);

/* What a raster operation's brush is, for its pattern. */
#define V9X_NV34_PATTERN_NONE       0ul /* the ROP must not read one        */
#define V9X_NV34_PATTERN_SOLID      1ul /* every pixel pattern_one          */
#define V9X_NV34_PATTERN_COLOR      2ul /* 8x8 pixels at the depth, packed  */
#define V9X_NV34_PATTERN_MONO       3ul /* 8 rows, a byte every 4, bit 7
                                         * leftmost; 0 bits pattern_zero,
                                         * 1 bits pattern_one               */

/*
 * Any GDI ternary raster operation (P F0h, S CCh, D AAh, the code the ROP
 * object takes) on one surface: through the GDI rectangle when the ROP
 * reads no source (copy 0), through the blit object from the same surface
 * when it does (copy 1). The 2D objects run in ROP_AND (their instance
 * words), so the ROP and pattern objects apply to both. A pattern is sent
 * as the pattern object's 8x8 colour pattern; a solid brush on a fill
 * becomes the rectangle colour instead, its ROP rewritten to read the
 * source where it read the pattern. ROP CCh is restored after, the state
 * every other builder and the HAL assume. Not measured yet: the pattern
 * object's colour type, its alignment, and ROPs through the blit object.
 */
struct v9x_nv34_rop {
    unsigned long limit_bytes;
    unsigned long offset;
    unsigned long pitch_bytes;
    unsigned long bytes_per_pixel;
    unsigned long rop;
    unsigned long copy;
    unsigned long source_left;
    unsigned long source_top;
    unsigned long left;
    unsigned long top;
    unsigned long width;
    unsigned long height;
    unsigned long pattern_kind;
    const unsigned char *pattern;
    unsigned long pattern_zero;
    unsigned long pattern_one;
};

v9x_status V9X_NV34_FAR v9x_nv34_build_rop(const struct v9x_nv34_rop *rop,
                                           struct v9x_nv34_op *op);

/*
 * A monochrome bitmap expanded onto the surface through the GDI rectangle
 * (xf86-video-nv's NVSubsequentScanlineCPUToScreenColorExpandFill): GDI's
 * text. The bitmap's top-left is at left, top; each row is row_dwords
 * dwords, bit 7 of its first byte the leftmost pixel (CGA6, sent with the
 * operation; the object's own format is LE). Set bits are foreground;
 * clear bits background, or left alone when transparent. Only the clip
 * rectangle (right and bottom exclusive, inside the bitmap) is drawn.
 *
 * The builder writes the opening; the caller then sends height *
 * row_dwords data dwords, in methods of at most V9X_NV34_EXPAND_CHUNK
 * dwords each headed by v9x_nv34_expand_data, then the two tail words
 * (xf86-video-nv's "hardware bug workaround", a write to the blit's
 * source point).
 *
 * left may be negative (GDI's bitmap for a string at x 0 starts left of
 * the surface): the point takes it as a 16-bit two's complement and the
 * clip, never negative, cuts it (xf86-video-nv's
 * LEFT_EDGE_CLIPPING_NEGATIVE_X).
 */
struct v9x_nv34_expand {
    unsigned long limit_bytes;
    unsigned long offset;
    unsigned long pitch_bytes;
    unsigned long bytes_per_pixel;
    long left;
    unsigned long top;
    unsigned long row_dwords;
    unsigned long height;
    unsigned long clip_left;
    unsigned long clip_top;
    unsigned long clip_right;
    unsigned long clip_bottom;
    unsigned long transparent;
    unsigned long foreground;
    unsigned long background;
};

#define V9X_NV34_EXPAND_CHUNK       128ul
#define V9X_NV34_EXPAND_TAIL_0      0x0004a300ul
#define V9X_NV34_EXPAND_TAIL_1      0x00000000ul

v9x_status V9X_NV34_FAR v9x_nv34_build_expand(
    const struct v9x_nv34_expand *expand, struct v9x_nv34_op *op);

/* The header for count (1 to V9X_NV34_EXPAND_CHUNK) data dwords. */
unsigned long V9X_NV34_FAR v9x_nv34_expand_data(unsigned long transparent,
                                                unsigned long count);

/* The method header: count << 18 | subchannel << 13 | method
 * (nv_local.h NVDmaStart; nv_dma.h's offsets carry the subchannel). */
unsigned long V9X_NV34_FAR v9x_nv34_header(unsigned long tag,
                                           unsigned long count);

/* Registers both sides read to share the channel: PFIFO's copy of DMA PUT
 * and GET (engine\fifo\regsnv04.h), equal once the pusher has caught up.
 * Every operation waits for idle first and then writes at PUT, so the HAL
 * and the 16-bit driver keep no position of their own. */
#define V9X_NV34_CACHE1_DMA_PUT     0x003240ul
#define V9X_NV34_CACHE1_DMA_GET     0x003244ul

#endif
