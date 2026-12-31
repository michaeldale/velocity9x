/*
 * GF108 (GeForce GT 630, Fermi) graphics engine: from switched on to a
 * channel's drawing state, and the method words of the 2D class (902Dh).
 * Phase 4 of docs\plans\nvidia-gf108-gt630.md.
 *
 * No I/O of its own: the caller gives the registers and the memory. The
 * order and the values are Linux nouveau's (nvkm/engine/gr/gf100.c,
 * ctxgf100.c, ctxgf108.c), for the one cluster this chip has. Unmeasured on
 * the card unless a record says so.
 *
 * Left out: the interrupt handler, nothing here enables one at the top; and
 * the table of clear values for compressed surfaces, of which there are
 * none.
 */
#ifndef VELOCITY9X_GF108_GR_H
#define VELOCITY9X_GF108_GR_H

#include "velocity9x/types.h"
#include "velocity9x/status.h"
#include "velocity9x/gf108_chan.h"

/* ---- Register lists and microcode (gf108_gr_lists.c, gf108_gr_fw.c). ---- */

/* value at address, and at count - 1 more places, pitch bytes apart. */
struct v9x_gf108_row {
    v9x_u32 address;
    v9x_u32 value;
    v9x_u8 count;
    v9x_u8 pitch;
};

struct v9x_gf108_list {
    const struct v9x_gf108_row *rows;
    v9x_u16 count;
    /* The class whose methods the rows are; 0 for registers. */
    v9x_u16 object;
};

#define V9X_GF108_LIST_INIT          0u
#define V9X_GF108_LIST_HUB           1u
#define V9X_GF108_LIST_GPC_0         2u
#define V9X_GF108_LIST_ZCULL         3u
#define V9X_GF108_LIST_GPC_1         4u
#define V9X_GF108_LIST_TPC           5u
#define V9X_GF108_LIST_ICMD          6u
#define V9X_GF108_LIST_METHODS       7u  /* and to the end */
#define V9X_GF108_LISTS              12u
extern const struct v9x_gf108_list v9x_gf108_lists[V9X_GF108_LISTS];

#define V9X_GF108_FECS_DATA_WORDS    193u
#define V9X_GF108_FECS_CODE_WORDS    768u
#define V9X_GF108_GPCCS_DATA_WORDS   25u
#define V9X_GF108_GPCCS_CODE_WORDS   448u
extern const v9x_u32 v9x_gf108_fecs_data[V9X_GF108_FECS_DATA_WORDS];
extern const v9x_u32 v9x_gf108_fecs_code[V9X_GF108_FECS_CODE_WORDS];
extern const v9x_u32 v9x_gf108_gpccs_data[V9X_GF108_GPCCS_DATA_WORDS];
extern const v9x_u32 v9x_gf108_gpccs_code[V9X_GF108_GPCCS_CODE_WORDS];

/* ---- The start. ---- */

/* 000200h: the engine, and a unit the BIOS leaves off without which FECS
 * waits for ever in its start-up. envytools' table calls it PFFB and says no
 * more. Of the six units nouveau adds by writing all ones there, this is the
 * one needed, measured on M-WR8B90. The caller switches both on, this one
 * first. */
#define V9X_GF108_PMC_FFB            0x08000000ul

struct v9x_gf108_card {
    v9x_u32 (*read)(v9x_u32 offset);
    void (*write)(v9x_u32 offset, v9x_u32 value);
    /* Until the register, masked, is value. V9X_FALSE when it gave up; 2
     * seconds is nouveau's limit. */
    v9x_u16 (*wait)(v9x_u32 offset, v9x_u32 mask, v9x_u32 value);
    /* At least 10 microseconds. */
    void (*pause)(void);
    /* What comes next, for a log that survives a hang; may be 0. */
    void (*note)(const char *step);
};

#define V9X_GF108_TPC_MAX            2ul

struct v9x_gf108_gr {
    v9x_u32 tpcs;            /* shader units, 1 or 2, in the one cluster */
    v9x_u32 rops;
    v9x_u32 context_bytes;   /* a channel's state, once FECS has counted */
    /* Where the microcode read back wrong: the port, the word, what it
     * said. Set with that error only. */
    v9x_u32 load_port;
    v9x_u32 load_word;
    v9x_u32 load_value;
};

/* Video memory for all channels, as the page directory maps it, 4 KiB
 * aligned; the same addresses physically, since the last two are used
 * without a page directory. */
struct v9x_gf108_gr_buffers {
    v9x_u32 pagepool;
    v9x_u32 bundle;
    v9x_u32 attribute;
    /* Where the memory unit puts reads and writes that fault (nouveau's
     * fb->mmu_rd and mmu_wr). */
    v9x_u32 fault_write;
    v9x_u32 fault_read;
};
#define V9X_GF108_PAGEPOOL_BYTES     0x08000ul
#define V9X_GF108_BUNDLE_BYTES       0x01800ul
/* For V9X_GF108_TPC_MAX units. */
#define V9X_GF108_ATTRIBUTE_BYTES    0x19200ul
#define V9X_GF108_FAULT_BYTES        0x20000ul

/*
 * Each returns 0, or the text of what went wrong; then the engine is to be
 * switched off (000200h bit 12), which leaves nothing of it behind.
 */

/* The units present. The engine has to be on. */
const char *v9x_gf108_gr_units(const struct v9x_gf108_card *card,
                               struct v9x_gf108_gr *gr);
/* Every register, then both microcontrollers loaded, read back and started.
 * gr from v9x_gf108_gr_units; its context_bytes is set. */
const char *v9x_gf108_gr_start(const struct v9x_gf108_card *card,
                               struct v9x_gf108_gr *gr,
                               const struct v9x_gf108_gr_buffers *buffers);
/* Makes the first drawing state and has FECS save it where the instance
 * block at physical address instance points (v9x_gf108_gr_instance). Every
 * channel's state starts as a copy of it. */
const char *v9x_gf108_gr_first_context(
    const struct v9x_gf108_card *card, const struct v9x_gf108_gr *gr,
    const struct v9x_gf108_gr_buffers *buffers, v9x_u32 instance);

/* ---- A channel's own state. ---- */

/* Points an instance block (v9x_gf108_chan_build's region starts with one)
 * at the state at context, 4 KiB aligned; 0 for none. */
#define V9X_GF108_INST_CONTEXT       0x210ul
void v9x_gf108_gr_instance(v9x_u32 *region, v9x_u32 context);

/* The registers that name the buffers, address and value pairs, which FECS
 * plays when it first loads a channel's state. Returns the pairs written, at
 * most V9X_GF108_BUFFER_PAIRS; list holds two words each. */
#define V9X_GF108_BUFFER_PAIRS       16ul
v9x_u32 v9x_gf108_gr_buffer_list(const struct v9x_gf108_gr *gr,
                                 const struct v9x_gf108_gr_buffers *buffers,
                                 v9x_u32 *list);
/* The first two words of a copy of the first state: pairs at list, 256-byte
 * aligned. */
void v9x_gf108_gr_context_head(v9x_u32 head[2], v9x_u32 list, v9x_u32 pairs);

/* ---- The 2D class. ---- */

/* Unlike the copy engine's, the class alone: engine 0 is graphics. */
#define V9X_GF108_2D_OBJECT          0x0000902dul
/* Mesa's subchannel for it. */
#define V9X_GF108_SUBC_2D            3ul
/* The most words any builder below writes. */
#define V9X_GF108_2D_MAX_WORDS       48ul

/*
 * What the class takes of a linear surface, measured on M-WR8B90 (docs\
 * decisions\2026-12-31-gf108-driver-2d.md): written, address and pitch
 * multiples of 128 bytes and no rectangle past the pitch; read, an address
 * on 64 and a pitch on 32, past the pitch or not. It stops with a data
 * error on anything else.
 */
#define V9X_GF108_2D_DEST_ALIGN      128ul
#define V9X_GF108_2D_SOURCE_ALIGN    64ul
#define V9X_GF108_2D_SOURCE_PITCH    32ul

/* A linear surface; bytes_per_pixel 1, 2 or 4. */
struct v9x_gf108_surface {
    v9x_u32 address;
    v9x_u32 pitch;
    v9x_u32 width;
    v9x_u32 height;
    v9x_u32 bytes_per_pixel;
};

struct v9x_gf108_area {
    v9x_u32 x;
    v9x_u32 y;
    v9x_u32 width;
    v9x_u32 height;
};

/* Each returns the words written, 0 for arguments it refuses. */
v9x_u32 v9x_gf108_push_2d_setup(v9x_u32 *push);
v9x_u32 v9x_gf108_push_2d_fill(v9x_u32 *push,
                               const struct v9x_gf108_surface *dest,
                               const struct v9x_gf108_area *area,
                               v9x_u32 colour);
/* source_x, source_y to area. Both surfaces of one pixel size. */
v9x_u32 v9x_gf108_push_2d_copy(v9x_u32 *push,
                               const struct v9x_gf108_surface *source,
                               v9x_u32 source_x, v9x_u32 source_y,
                               const struct v9x_gf108_surface *dest,
                               const struct v9x_gf108_area *area);

/*
 * The same for a rectangle given by its first byte, whatever its address and
 * pitch: 800 pixels of 8 or 16 bpp are not whole 128 bytes. A pitch doubled
 * often enough is, so the lines go in passes: with 2, the even lines and
 * then the odd ones. A pass starts on the boundary before its first pixel.
 * Source and destination must not overlap (v9x_ga102_blt_overlaps).
 */
#define V9X_GF108_2D_PASSES_MAX      16ul
/*
 * The engine draws so many pixels a second, whatever their size: on
 * M-WR8B90 a 512x512 fill took 325 us at 8 bpp as at 32, and the CPU 129
 * at 8. So a rectangle all of whose addresses, pitches and lines are whole
 * words is drawn as one of 32 bpp and a quarter the width; of whole halves,
 * likewise. Changes blt; a colour is repeated to fill the larger pixel.
 */
void v9x_gf108_2d_widen(struct v9x_gf108_blt *blt, v9x_u16 copy);
/* How many passes, at most the height; 0 for a rectangle passes cannot do:
 * a pixel across a boundary, a line longer than its pitch, or a pitch no 16
 * lines of which come out even. copy 0 is a fill. */
v9x_u32 v9x_gf108_2d_passes(const struct v9x_gf108_blt *blt, v9x_u16 copy);
/* One of them; passes from v9x_gf108_2d_passes. Returns the words. */
v9x_u32 v9x_gf108_push_2d_pass(v9x_u32 *push, const struct v9x_gf108_blt *blt,
                               v9x_u16 copy, v9x_u32 passes, v9x_u32 pass);

/* The host waits for the engine to be idle, then writes payload. */
v9x_u32 v9x_gf108_push_idle_release(v9x_u32 *push, v9x_u32 address,
                                    v9x_u32 payload);

#endif
