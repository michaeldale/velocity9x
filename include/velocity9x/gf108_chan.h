/*
 * GF108 (GeForce GT 630, Fermi) host channel and copy engine structures,
 * built for the CPU to write into video memory.
 *
 * One GPFIFO channel (class 906Fh), a page directory mapping only the span
 * it is given, and the method words for copy engine 0 (class 90B5h). Pure
 * policy, integer only, no I/O: the caller writes the region through BAR1,
 * which is linear while 001704h bit 31 is clear, and writes the registers
 * this header names. Phase 3 of docs\plans\nvidia-gf108-gt630.md.
 *
 * The encodings are Linux nouveau's (nvkm/engine/fifo/gf100.c,
 * nvkm/subdev/mmu/vmmgf100.c, nvkm/engine/falcon.c, cl906f.h). The copy
 * class is not a chip's but the microcode's: its methods are those
 * nvkm/engine/ce/fuc/com.fuc handles. Unmeasured on the card unless a
 * record says so. The layout is ours.
 */
#ifndef VELOCITY9X_GF108_CHAN_H
#define VELOCITY9X_GF108_CHAN_H

#include "velocity9x/types.h"
#include "velocity9x/status.h"
#include "velocity9x/ga102_chan.h"

/* ---- The region: offsets from its base, in bytes. ---- */

/* Instance block, 4 KiB: channel state, page directory pointer. */
#define V9X_GF108_INST               0x00000ul
/* The page directory, cut to 512 entries; the limit in the instance block
 * says so. Each entry reaches 64 MiB, because 100C80h bit 0 reads 1 on this
 * card (vmmgf100.c gf100_vmm_desc_16_12). */
#define V9X_GF108_PGD                0x01000ul
/* The runlist: one channel, 8 bytes. */
#define V9X_GF108_RUNLIST            0x02000ul
#define V9X_GF108_RUNLIST_COUNT      1ul
/* What the copy engine's microcode saves of a channel, 256 bytes. */
#define V9X_GF108_COPY_CONTEXT       0x03000ul
/* The ring of pushbuffer pointers: 512 entries of 8 bytes. */
#define V9X_GF108_GPFIFO             0x04000ul
#define V9X_GF108_GPFIFO_ENTRIES     512ul
#define V9X_GF108_GPFIFO_LOG2        9ul
/* Words the host and the engine write when work is done. */
#define V9X_GF108_SEMAPHORE          0x05000ul
#define V9X_GF108_STRUCT_BYTES       0x06000ul
#define V9X_GF108_STRUCT_WORDS       (V9X_GF108_STRUCT_BYTES / 4ul)
/* The method words, past the structures. */
#define V9X_GF108_PUSH               0x10000ul
#define V9X_GF108_PUSH_BYTES         0x10000ul
/* The page table: 16,384 small pages, 128 KiB. Pages must be the small
 * kind. Memory reached through large pages is laid out differently from what
 * the CPU sees through BAR1 without a table: on M-WR8B90 each 64 KiB large
 * page had its first KiB in place and the memory of offset 1000h at 400h. */
#define V9X_GF108_SPT                0x20000ul
/* A page for every channel the chip has. The host watches CPU writes to
 * this span of BAR1 for GP_PUT; there is no doorbell. */
#define V9X_GF108_USERD              0x80000ul
#define V9X_GF108_USERD_PAGE         0x01000ul
#define V9X_GF108_CHANNEL_LIMIT      128ul
#define V9X_GF108_USERD_BYTES        (V9X_GF108_CHANNEL_LIMIT * \
                                      V9X_GF108_USERD_PAGE)
#define V9X_GF108_USERD_GP_GET       0x00088ul
#define V9X_GF108_USERD_GP_PUT       0x0008cul

#define V9X_GF108_PAGE_BYTES         0x00001000ul
#define V9X_GF108_PAGE_SHIFT         12u
/* What one directory entry, and so the one table, reaches. */
#define V9X_GF108_TABLE_REACH        0x04000000ul
#define V9X_GF108_TABLE_PAGES        0x4000ul
#define V9X_GF108_TABLE_BYTES        0x00020000ul
/* Where the entry for an address lies in its table. */
#define V9X_GF108_PTE_OFFSET(address) \
    ((((v9x_u32)(address) >> V9X_GF108_PAGE_SHIFT) & \
      (V9X_GF108_TABLE_PAGES - 1ul)) * 8ul)

/* ---- Registers (fifo/gf100.c, mmu/vmmgf100.c, bar/g84.c). ---- */

#define V9X_GF108_PMC_ENABLE         0x000200ul
#define V9X_GF108_PMC_COPY0          0x00000040ul
#define V9X_GF108_PMC_FIFO           0x00000100ul
#define V9X_GF108_PMC_GRAPH          0x00001000ul
#define V9X_GF108_PBDMA_ENABLE       0x000204ul
#define V9X_GF108_FIFO_INTR          0x002100ul
#define V9X_GF108_FIFO_CONTROL       0x002200ul
#define V9X_GF108_FIFO_PBDMAS        0x002204ul
/* Which host unit serves which engine, six registers. */
#define V9X_GF108_FIFO_ASSIGN        0x002208ul
#define V9X_GF108_USERD_BASE         0x002254ul
#define V9X_GF108_USERD_BASE_ON      0x10000000ul
#define V9X_GF108_RL_ADDRESS         0x002270ul
#define V9X_GF108_RL_COUNT           0x002274ul
#define V9X_GF108_RL_COUNT_BASE      0x01f00000ul
#define V9X_GF108_RL_STATUS          0x00227cul
#define V9X_GF108_RL_PENDING         0x00100000ul
/* Engines the host leaves alone, a bit each (gf100_runl_block). */
#define V9X_GF108_RL_BLOCK           0x002630ul
#define V9X_GF108_PREEMPT            0x002634ul
#define V9X_GF108_PREEMPT_PENDING    0x00100000ul
#define V9X_GF108_FIFO_2A04          0x002a04ul
#define V9X_GF108_FIFO_2A04_VALUE    0xbffffffful
#define V9X_GF108_CHAN_INST(channel)    (0x003000ul + (channel) * 8ul)
#define V9X_GF108_CHAN_CONTROL(channel) (0x003004ul + (channel) * 8ul)
#define V9X_GF108_CHAN_BOUND         0xc0000000ul
/* nouveau starts a channel on engine 1Fh, none. The host then puts it on
 * engine 0, graphics, and never runs it while that is off: measured on
 * M-WR8B90. Named copy engine 0 instead, it runs. */
#define V9X_GF108_CHAN_START         0x00040001ul
#define V9X_GF108_CHAN_STOP          0x001f0000ul
/* The control word's engine field, and nouveau's start. */
#define V9X_GF108_CHAN_START_NONE    0x001f0001ul
#define V9X_GF108_MMU_CONTROL        0x100c80ul
#define V9X_GF108_MMU_LARGE_64K      0x00000001ul
#define V9X_GF108_MMU_FLUSH_SENT     0x00008000ul
#define V9X_GF108_MMU_FLUSH_PDB      0x100cb8ul
#define V9X_GF108_MMU_FLUSH_GO       0x100cbcul
#define V9X_GF108_MMU_FLUSH_ALL      0x80000001ul
/* The same for a table only the BARs use (gf100_vmm_flush). */
#define V9X_GF108_MMU_FLUSH_BAR      0x80000005ul
#define V9X_GF108_BAR1_TABLE         0x001704ul
#define V9X_GF108_BAR1_TABLE_ON      0x80000000ul
#define V9X_GF108_RL_INTR            0x002a00ul

/* ---- The copy engine's microcode (gf108_ce_fw.c). ---- */

#define V9X_GF108_CE_CODE_WORDS      384u
#define V9X_GF108_CE_DATA_WORDS      138u
extern const v9x_u32 v9x_gf108_ce_code[V9X_GF108_CE_CODE_WORDS];
extern const v9x_u32 v9x_gf108_ce_data[V9X_GF108_CE_DATA_WORDS];

/* ---- Method words. ---- */

/* The class and, from bit 16, the engine it lives on (nouveau_bo.c). The
 * class alone sends the subchannel to engine 0, graphics: on M-WR8B90 the
 * channel then waited for an engine that was off. */
#define V9X_GF108_COPY_OBJECT        0x000490b5ul
/* nouveau's copy subchannel. */
#define V9X_GF108_SUBC_COPY          4ul
/* The most words any builder below writes. */
#define V9X_GF108_PUSH_MAX_WORDS     32ul

/* The microcode refuses a value with bits above these (com.fuc's dispatch
 * table) and stops the channel. */
#define V9X_GF108_COPY_WIDTH_MAX     0x0000fffful
#define V9X_GF108_COPY_LINES_MAX     0x00001ffful
#define V9X_GF108_COPY_PITCH_MAX     0x0007fffful

/* A rectangle for the copy engine: the RTX 3080's, so that its overlap test
 * and its bands (v9x_ga102_blt_overlaps, v9x_ga102_band) serve here too.
 * bytes_per_pixel is 1, 2 or 4. */
#define v9x_gf108_blt v9x_ga102_blt

/*
 * Fills region, V9X_GF108_STRUCT_WORDS dwords, for a region at video memory
 * address base (4 KiB aligned) of which the engine reaches the 64 MiB block
 * it lies in, as far as the page table at base + V9X_GF108_SPT maps it. The
 * caller clears that table and writes entries from v9x_gf108_pages at
 * V9X_GF108_PTE_OFFSET; an address without one faults. channel is the id, 0
 * to 127. The USERD pages are the caller's to clear too.
 */
v9x_status v9x_gf108_chan_build(v9x_u32 base, v9x_u32 channel,
                                v9x_u32 *region, v9x_u32 region_words);

/* Entries for pages whole small pages from video memory address first on,
 * two dwords each. */
void v9x_gf108_pages(v9x_u32 first, v9x_u32 pages, v9x_u32 *entries);
/* The high word of an entry whose page is of a kind (tiled surfaces). */
#define V9X_GF108_PTE_KIND(kind)     ((v9x_u32)(kind) << 4)

/* Another 64 MiB for the engine: the page table at table, 4 KiB aligned,
 * serves the block address lies in. region is v9x_gf108_chan_build's. */
void v9x_gf108_chan_table(v9x_u32 *region, v9x_u32 address, v9x_u32 table);

/*
 * BAR1's own page table: an instance block and a directory for the first
 * bytes of BAR1 (128 MiB at most), V9X_GF108_BAR_WORDS dwords, for a region
 * at base (4 KiB aligned). One page table for each 64 MiB follows at base +
 * V9X_GF108_BAR_SPT, the caller's to write with v9x_gf108_pages, every
 * address mapped to itself. BAR1 then shows what it shows without a table.
 * The channel does not need it: on M-WR8B90 the host sees GP_PUT written
 * through BAR1 either way. It is for reaching memory past BAR1's end.
 */
#define V9X_GF108_BAR_INST           0x00000ul
#define V9X_GF108_BAR_PGD            0x01000ul
#define V9X_GF108_BAR_BYTES          0x02000ul
#define V9X_GF108_BAR_WORDS          (V9X_GF108_BAR_BYTES / 4ul)
#define V9X_GF108_BAR_SPT            0x02000ul
#define V9X_GF108_BAR_SPAN_MAX       0x08000000ul
v9x_status v9x_gf108_bar_build(v9x_u32 base, v9x_u32 bytes, v9x_u32 *region,
                               v9x_u32 region_words);

/* One ring entry: words method words at address. */
void v9x_gf108_gp_entry(v9x_u32 address, v9x_u32 words, v9x_u32 entry[2]);

/* Each builder writes at most V9X_GF108_PUSH_MAX_WORDS and returns how many
 * it wrote; 0 means the arguments were refused. */

/* The host itself writes payload at address; no engine is involved. */
v9x_u32 v9x_gf108_push_host_release(v9x_u32 *push, v9x_u32 address,
                                    v9x_u32 payload);
/* Names the copy class on its subchannel. */
v9x_u32 v9x_gf108_push_bind(v9x_u32 *push);
/* A fill, then payload written at semaphore; semaphore 0 for none. */
v9x_u32 v9x_gf108_push_fill(v9x_u32 *push, const struct v9x_gf108_blt *blt,
                            v9x_u32 semaphore, v9x_u32 payload);
/* A copy, likewise. The engine's order within a copy is not documented, so
 * source and destination must not overlap: v9x_ga102_blt_overlaps says. */
v9x_u32 v9x_gf108_push_copy(v9x_u32 *push, const struct v9x_gf108_blt *blt,
                            v9x_u32 semaphore, v9x_u32 payload);

#endif
