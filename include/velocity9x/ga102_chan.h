/*
 * GA102 (GeForce RTX 3080) host channel and copy engine structures, built
 * for the CPU to write into video memory.
 *
 * One channel (class C56Fh) on a copy engine's own runlist, a page
 * directory mapping only the span it is given, and the method words for
 * the copy engine (class C7B5h). Pure policy, integer only, no I/O: the
 * caller writes the region through BAR1, which is linear while B80F40h
 * bit 31 is clear, and writes the registers this header names. Phase 3 of
 * docs\plans\nvidia-ga102-rtx3080.md.
 *
 * The encodings are Linux nouveau's (nvkm/engine/fifo/ga100.c, gv100.c,
 * nvkm/subdev/mmu/vmmgp100.c, vmmgv100.c, vmmtu102.c) and NVIDIA's class
 * headers (open-gpu-doc clc56f.h, clc7b5.h), unmeasured on the card unless
 * a record says so. The layout is ours.
 */
#ifndef VELOCITY9X_GA102_CHAN_H
#define VELOCITY9X_GA102_CHAN_H

#include "velocity9x/types.h"
#include "velocity9x/status.h"

/* ---- The region: offsets from its base, in bytes. ---- */

/* Instance block, 4 KiB: channel state, page directory pointer. */
#define V9X_GA102_INST               0x00000ul
/* The page directories, top first (vmmgp100.c: 2, 9, 9 and 8 bits). The
 * last one maps 2 MiB pages itself, so there are no page tables. */
#define V9X_GA102_PD3                0x01000ul
#define V9X_GA102_PD2                0x02000ul
#define V9X_GA102_PD1                0x03000ul
#define V9X_GA102_PD0                0x04000ul
/* The runlist: a group entry and one channel entry, 16 bytes each. */
#define V9X_GA102_RUNLIST            0x05000ul
#define V9X_GA102_RUNLIST_COUNT      2ul
/* USERD, 512 bytes; the engine reads GP_PUT here and writes GP_GET. */
#define V9X_GA102_USERD              0x06000ul
#define V9X_GA102_USERD_BYTES        0x00200ul
#define V9X_GA102_USERD_GP_GET       0x00088ul
#define V9X_GA102_USERD_GP_PUT       0x0008cul
/* The ring of pushbuffer pointers: 512 entries of 8 bytes. */
#define V9X_GA102_GPFIFO             0x07000ul
#define V9X_GA102_GPFIFO_ENTRIES     512ul
#define V9X_GA102_GPFIFO_LOG2        9ul
/* The fault method buffer the copy engine's context wants (gv100.c). */
#define V9X_GA102_FAULT_BUFFER       0x08000ul
/* Words the engine writes when work is done. */
#define V9X_GA102_SEMAPHORE          0x09000ul
#define V9X_GA102_STRUCT_BYTES       0x0a000ul
#define V9X_GA102_STRUCT_WORDS       (V9X_GA102_STRUCT_BYTES / 4ul)
/* The method words, past the structures. */
#define V9X_GA102_PUSH               0x10000ul
#define V9X_GA102_PUSH_BYTES         0x10000ul

/* The page directory maps video memory at the same address, in 2 MiB
 * pages; one PD0 reaches 512 MiB. */
#define V9X_GA102_PAGE_BYTES         0x00200000ul

/* ---- Registers, relative to a runlist's base (fifo/ga100.c). ---- */

#define V9X_GA102_RL_CHANNELS        0x004ul
#define V9X_GA102_RL_PBDMA           0x010ul
#define V9X_GA102_RL_ADDR_LOW        0x080ul
#define V9X_GA102_RL_ADDR_HIGH       0x084ul
#define V9X_GA102_RL_COUNT           0x088ul
#define V9X_GA102_RL_INFO            0x08cul
#define V9X_GA102_RL_INFO_PENDING    0x00008000ul
#define V9X_GA102_RL_DOORBELL        0x090ul
#define V9X_GA102_RL_PREEMPT         0x098ul
#define V9X_GA102_RL_PREEMPT_GROUP   0x01000000ul
#define V9X_GA102_RL_PREEMPT_PENDING 0x00100000ul
#define V9X_GA102_RL_INTR            0x100ul
#define V9X_GA102_RL_ENGINE          0x200ul
#define V9X_GA102_RL_DOORBELL_EN     0x300ul
#define V9X_GA102_RL_DOORBELL_ON     0x80000000ul

/* A channel table entry's commands. */
#define V9X_GA102_CHAN_START         0x00000002ul
#define V9X_GA102_CHAN_STOP          0x00000003ul
#define V9X_GA102_CHAN_UNBIND        0xfffffffful

/* The page table flush (vmmtu102.c). */
#define V9X_GA102_FLUSH_PDB_LOW      0xb830a0ul
#define V9X_GA102_FLUSH_PDB_HIGH     0xb830a4ul
#define V9X_GA102_FLUSH_TRIGGER      0xb830b0ul
#define V9X_GA102_FLUSH_GO           0x80000000ul
#define V9X_GA102_FLUSH_PAGE_ALL     0x00000001ul

/* ---- Method words. ---- */

#define V9X_GA102_COPY_CLASS         0xc7b5ul
/* nouveau's copy subchannel. */
#define V9X_GA102_SUBC_COPY          4ul
/* The most words any builder below writes. */
#define V9X_GA102_PUSH_MAX_WORDS     32ul

/* A rectangle for the copy engine: byte addresses the page directory maps,
 * pitches in bytes. */
struct v9x_ga102_blt {
    v9x_u32 source;
    v9x_u32 source_pitch;
    v9x_u32 dest;
    v9x_u32 dest_pitch;
    v9x_u32 width;           /* pixels */
    v9x_u32 height;          /* lines */
    v9x_u32 bytes_per_pixel; /* 1, 2 or 4; of a copy 8 or 16 too */
    v9x_u32 colour;          /* fills only */
};

/*
 * Fills region, V9X_GA102_STRUCT_WORDS dwords, for a region at video memory
 * address base (2 MiB aligned). map_start and map_bytes are what the engine
 * may reach, whole 2 MiB pages inside one 512 MiB block that hold the
 * region's first page; an address outside them faults. channel is the id,
 * 1 to 2047; vector the copy engine's non-stall interrupt vector as read
 * from the chip.
 */
v9x_status v9x_ga102_chan_build(v9x_u32 base, v9x_u32 map_start,
                                v9x_u32 map_bytes, v9x_u32 channel,
                                v9x_u32 vector, v9x_u32 *region,
                                v9x_u32 region_words);

/*
 * Maps memory the region already maps a second time, at address, with a page
 * kind: tiled surfaces need one, and the CPU's own view needs kind 0. All
 * three are whole 2 MiB pages; address lies in the same 512 MiB and nothing
 * may be mapped there yet.
 */
/* NV_MMU_PTE_KIND_GENERIC_MEMORY (NVIDIA's published tu102 dev_mmu.h):
 * tiled colour, uncompressed. */
#define V9X_GA102_KIND_GENERIC       0x06ul
/* NV_MMU_PTE_KIND_Z16, the same header's: 16-bit Z, uncompressed. */
#define V9X_GA102_KIND_Z16           0x01ul
/* NV_MMU_PTE_KIND_S8Z24: 24-bit Z with stencil above it, uncompressed. */
#define V9X_GA102_KIND_S8Z24         0x03ul
v9x_status v9x_ga102_chan_alias(v9x_u32 *region, v9x_u32 region_words,
                                v9x_u32 memory, v9x_u32 bytes,
                                v9x_u32 address, v9x_u32 kind);

/*
 * Entries for a directory already in use, for the caller to write at
 * V9X_GA102_PD0_ENTRY(address) and flush. An entry is either a 2 MiB page
 * of video memory or a table of 512 pages of 4 KiB, each of which is a page
 * of the host's memory.
 */
#define V9X_GA102_PD0_ENTRY(address) \
    (V9X_GA102_PD0 + (((v9x_u32)(address) >> 21) & 0xfful) * 16ul)
#define V9X_GA102_SMALL_PAGE         0x1000ul
#define V9X_GA102_SMALL_PAGES        512ul
/* A table of them: 4 KiB, 4 KiB aligned. */
#define V9X_GA102_SMALL_TABLE_BYTES  0x1000ul
void v9x_ga102_page_large(v9x_u32 memory, v9x_u32 kind, v9x_u32 entry[4]);
void v9x_ga102_page_table(v9x_u32 table, v9x_u32 entry[4]);
/* One 8-byte entry of such a table. */
void v9x_ga102_page_host(v9x_u32 physical, v9x_u32 entry[2]);

/* One ring entry: words method words at address. */
void v9x_ga102_gp_entry(v9x_u32 address, v9x_u32 words, v9x_u32 entry[2]);

/* Each builder writes at most V9X_GA102_PUSH_MAX_WORDS and returns how many
 * it wrote; 0 means the arguments were refused. */

/* The host itself writes payload at address; no engine is involved. */
v9x_u32 v9x_ga102_push_host_release(v9x_u32 *push, v9x_u32 address,
                                    v9x_u32 payload);
/* Names the copy class on its subchannel. */
v9x_u32 v9x_ga102_push_bind(v9x_u32 *push);
/* A fill, then payload written at semaphore; semaphore 0 for none. */
v9x_u32 v9x_ga102_push_fill(v9x_u32 *push, const struct v9x_ga102_blt *blt,
                            v9x_u32 semaphore, v9x_u32 payload);
/* A copy, likewise. The engine's order within a copy is not documented, so
 * source and destination must not overlap: v9x_ga102_blt_overlaps says. */
v9x_u32 v9x_ga102_push_copy(v9x_u32 *push, const struct v9x_ga102_blt *blt,
                            v9x_u32 semaphore, v9x_u32 payload);
/* Whether the byte spans of source and destination meet. */
v9x_u16 v9x_ga102_blt_overlaps(const struct v9x_ga102_blt *blt);
/*
 * An overlapping copy goes through scratch memory in bands of whole lines,
 * each copied out before the next is read. Fills band with number index,
 * counted from 0 in the order that never writes a line still to be read:
 * from the top when the destination is below the source in memory, else
 * from the bottom. False after the last band, and always for a copy bands
 * cannot do: pitches that differ, lines longer than the pitch, or a line
 * that does not fit scratch_bytes. *scratch_pitch is the pitch a band has
 * in the scratch.
 */
v9x_u16 v9x_ga102_band(const struct v9x_ga102_blt *blt,
                       v9x_u32 scratch_bytes, v9x_u32 index,
                       struct v9x_ga102_blt *band,
                       v9x_u32 *scratch_pitch);

#endif
