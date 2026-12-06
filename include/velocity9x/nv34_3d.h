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
#define V9X_NV34_3D_STREAM_MAX      512u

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
 * offsets down to 64, nv30_state_validate.c); the depth buffer has the
 * colour buffer's pitch. Width and height at most 4096.
 */
struct v9x_nv34_3d_target {
    unsigned long colour_offset;
    unsigned long depth_offset;
    unsigned long pitch_bytes;
    unsigned long bytes_per_pixel;
    unsigned long width;
    unsigned long height;
};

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

/* Selects the fragment program at program_offset in video memory, with
 * no texture units (FP_ACTIVE_PROGRAM, FP_CONTROL, FP_REG_CONTROL,
 * TEX_UNITS_ENABLE, as Mesa's nv30_fragprog_validate sends them). */
v9x_status v9x_nv34_3d_build_program(unsigned long program_offset,
                                     struct v9x_nv34_3d_stream *stream);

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
