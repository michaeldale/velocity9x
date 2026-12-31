/*
 * AMD Evergreen (Radeon HD 5450, Cedar) async DMA engine: register offsets,
 * packets, and the rows of a DirectDraw fill or copy.
 *
 * Pure policy, no I/O. Evergreen has no fixed-function 2D engine; the DMA
 * engine copies and fills linear runs of VRAM, so a rectangle is one packet
 * per row, or one packet when the rows are contiguous. The caller writes the
 * packets into the ring, padded to V9X_EG_DMA_ALIGN_DWORDS with NOPs, flushes
 * HDP and moves the write pointer.
 *
 * Offsets, fields and packet formats are Linux radeon's evergreend.h and
 * r600d.h, the packet layouts its evergreen_cs.c DMA parser
 * (build\external\evergreen\linux-radeon\). Every packet kind used here ran
 * byte-exact on M-BXMFA8's HD 5450, five runs in a row
 * (docs\decisions\2026-10-26-cedar-dma-write-probe.md): dword-aligned copy,
 * byte-aligned copy, an overlapping dword copy (memmove semantics), and
 * constant fill. An overlapping byte copy was not measured, so it is refused.
 * That overlapping copy was a few dwords; a long run is copied front to back,
 * and one that overlaps downward reads its own output (measured on the t630's
 * SDMA, 2026-12-30), so the planner never makes one.
 */
#ifndef VELOCITY9X_EG_DMA_H
#define VELOCITY9X_EG_DMA_H

#include "velocity9x/status.h"

/* Registers through BAR2, the 128 KiB register window. */
#define V9X_EG_MMIO_BYTES               0x00020000ul
#define V9X_EG_SRBM_STATUS2             0x0ec4ul
#define V9X_EG_SRBM_SOFT_RESET          0x0e60ul
#define V9X_EG_MC_VM_FB_LOCATION        0x2024ul
#define V9X_EG_CONFIG_MEMSIZE           0x5428ul
#define V9X_EG_HDP_MEM_COHERENCY_FLUSH  0x5480ul
#define V9X_EG_DMA_RB_CNTL              0xd000ul
#define V9X_EG_DMA_RB_BASE              0xd004ul
#define V9X_EG_DMA_RB_RPTR              0xd008ul
#define V9X_EG_DMA_RB_WPTR              0xd00cul
#define V9X_EG_DMA_RB_RPTR_ADDR_HI      0xd01cul
#define V9X_EG_DMA_RB_RPTR_ADDR_LO      0xd020ul
#define V9X_EG_DMA_IB_CNTL              0xd024ul
#define V9X_EG_DMA_CNTL                 0xd02cul
#define V9X_EG_DMA_SEM_INCOMPLETE       0xd044ul
#define V9X_EG_DMA_SEM_WAIT_FAIL        0xd048ul
#define V9X_EG_DMA_MODE                 0xd0bcul

/* Fields. SRBM_STATUS2 bit 5 DMA_BUSY; SRBM_SOFT_RESET bit 20 the DMA
 * block; DMA_RB_CNTL bit 0 enable and 5:1 log2 of the ring dwords;
 * DMA_IB_CNTL bit 0 enable; DMA_CNTL bit 28 the context-empty interrupt,
 * which nothing here services. MC_VM_FB_LOCATION 15:0 is the start of VRAM
 * in the GPU's address space, in 16 MiB units. */
#define V9X_EG_DMA_BUSY                 0x00000020ul
#define V9X_EG_SOFT_RESET_DMA           0x00100000ul
#define V9X_EG_DMA_RB_ENABLE            0x00000001ul
#define V9X_EG_DMA_RB_SIZE_SHIFT        1
#define V9X_EG_DMA_IB_ENABLE            0x00000001ul
#define V9X_EG_CTXEMPTY_INT_ENABLE      0x10000000ul
#define V9X_EG_FB_START_MASK            0x0000fffful
#define V9X_EG_FB_UNIT_SHIFT            24

/* The Fusion chips' two differences (Linux's CHIP_PALM, CHIP_SUMO and
 * CHIP_SUMO2 branches). MC_FUS_VM_FB_OFFSET 23:20 are the same bits of
 * VRAM's start, below MC_VM_FB_LOCATION's units (evergreen_mc_program), and
 * CONFIG_MEMSIZE counts bytes where the discrete chips' counts MiB
 * (evergreen_mc_init). The byte range is the one the mini-VDD's EG_MAP
 * takes (loader.asm, V9X_R6_MEMSIZE_*). */
#define V9X_EG_MC_FUS_VM_FB_OFFSET      0x2898ul
#define V9X_EG_FUS_FB_START_MASK        0x00f00000ul
#define V9X_EG_MEMSIZE_MIN_MIB          256ul
#define V9X_EG_MEMSIZE_MAX_MIB          4096ul
#define V9X_EG_FUS_MEMSIZE_MIN          0x10000000ul
#define V9X_EG_FUS_MEMSIZE_MAX          0x40000000ul

/* The ring window the mini-VDD maps: BAR0 + 240 MiB, 64 KiB, past the
 * 16 MiB the driver maps for the heap (V9XMINI_FN_EG_MAP). The ring takes
 * the first 32 KiB; the fence dword sits behind it. */
#define V9X_EG_RING_WINDOW_OFFSET       0x0f000000ul
#define V9X_EG_RING_WINDOW_BYTES        0x00010000ul
#define V9X_EG_RING_LOG2_DWORDS         13ul
#define V9X_EG_RING_DWORDS              (1ul << V9X_EG_RING_LOG2_DWORDS)
#define V9X_EG_RING_FENCE_OFFSET        (V9X_EG_RING_DWORDS * 4ul)

/* Packets: evergreend.h DMA_PACKET, command 31:28, sub-command 27:20,
 * count 19:0. */
#define V9X_EG_DMA_CMD_COPY             0x3ul
#define V9X_EG_DMA_CMD_FENCE            0x6ul
#define V9X_EG_DMA_CMD_CONSTANT_FILL    0xdul
#define V9X_EG_DMA_CMD_NOP              0xful
#define V9X_EG_DMA_COPY_DWORD           0x00ul
#define V9X_EG_DMA_COPY_BYTE            0x40ul
#define V9X_EG_DMA_COUNT_MAX            0x000ffffful
#define V9X_EG_DMA_NOP                  0xf0000000ul

/* Linux pads every DMA submission to 16 dwords (the ring's align_mask). */
#define V9X_EG_DMA_ALIGN_DWORDS         16ul

/* Dwords one row's packet takes: a copy 5, a fill 4, a fence 4. */
#define V9X_EG_DMA_COPY_DWORDS          5ul
#define V9X_EG_DMA_FILL_DWORDS          4ul
#define V9X_EG_DMA_FENCE_DWORDS         4ul
#define V9X_EG_DMA_PACKET_DWORDS_MAX    5ul

/*
 * A planned operation: rows packets, row i at first + i * step on each
 * side (step negative when the copy runs bottom-up). One row when the rows
 * are contiguous. Addresses here are bits 31:0 of the GPU address; bits
 * 39:32 are the same for the whole heap and are passed to
 * v9x_eg_dma_plan_row, which puts them in each packet's high field (0 on
 * M-BXMFA8's Cedar, 0Fh on M-D7TFW4's Caicos).
 */
struct v9x_eg_dma_plan {
    v9x_u32 kind;               /* V9X_EG_DMA_PLAN_FILL or _COPY */
    v9x_u32 rows;
    v9x_u32 row_bytes;
    v9x_u32 destination;        /* GPU address of the first row emitted */
    v9x_u32 source;
    v9x_u32 destination_step;   /* two's complement */
    v9x_u32 source_step;
    v9x_u32 value;              /* the fill dword, replicated */
    v9x_u32 byte_copy;          /* non-zero: sub-command 40h */
};

#define V9X_EG_DMA_PLAN_FILL            1ul
#define V9X_EG_DMA_PLAN_COPY            2ul

struct v9x_eg_dma_fill {
    v9x_u32 gpu_base;           /* GPU address of heap offset 0 */
    v9x_u32 vram_bytes;         /* the heap: offsets must stay below this */
    v9x_u32 target_offset;
    v9x_u32 pitch_bytes;
    v9x_u32 bytes_per_pixel;
    v9x_u32 left;
    v9x_u32 top;
    v9x_u32 width;
    v9x_u32 height;
    v9x_u32 color;
};

struct v9x_eg_dma_copy {
    v9x_u32 gpu_base;
    v9x_u32 vram_bytes;
    v9x_u32 source_offset;
    v9x_u32 source_pitch_bytes;
    v9x_u32 destination_offset;
    v9x_u32 destination_pitch_bytes;
    v9x_u32 bytes_per_pixel;
    v9x_u32 source_left;
    v9x_u32 source_top;
    v9x_u32 destination_left;
    v9x_u32 destination_top;
    v9x_u32 width;
    v9x_u32 height;
};

/* V9X_STATUS_OK with the plan; INVALID_ARGUMENT for a rectangle outside
 * memory or a 4 GiB address space; UNSUPPORTED for what the engine was not
 * measured doing: a fill row that does not start and end on a dword, 24 bpp,
 * or an overlapping copy that would need byte mode. */
v9x_status v9x_eg_dma_plan_fill(const struct v9x_eg_dma_fill *fill,
                                struct v9x_eg_dma_plan *plan);
v9x_status v9x_eg_dma_plan_copy(const struct v9x_eg_dma_copy *copy,
                                struct v9x_eg_dma_plan *plan);

/* Writes row index's packet to out (at least V9X_EG_DMA_PACKET_DWORDS_MAX
 * dwords) and returns its dword count; 0 for an index past the plan.
 * address_high is bits 39:32 of both sides' GPU addresses: a copy carries
 * it in dwords 3 and 4, a fill in dword 3 bits 23:16 (evergreen_cs.c). */
v9x_u32 v9x_eg_dma_plan_row(const struct v9x_eg_dma_plan *plan,
                            v9x_u32 index, v9x_u32 address_high,
                            v9x_u32 *out);

/* A fence: writes value to the GPU address (bits 39:32 in address_high,
 * dword 2, as evergreen_dma_fence_ring_emit sends it) when the engine
 * reaches it. Returns V9X_EG_DMA_FENCE_DWORDS. */
v9x_u32 v9x_eg_dma_fence(v9x_u32 address_high, v9x_u32 gpu_address,
                         v9x_u32 value, v9x_u32 *out);

/* DMA_RB_BASE: the ring's 40-bit GPU address shifted right by 8, which
 * fits the register whole (r600_dma_resume). */
v9x_u32 v9x_eg_dma_ring_base(v9x_u32 address_high, v9x_u32 address_low);

/* NOP dwords that take a write position, in dwords, to the next
 * V9X_EG_DMA_ALIGN_DWORDS boundary. */
v9x_u32 v9x_eg_dma_pad(v9x_u32 position);

/* The write position, in dwords, after count dwords are put at wptr and
 * padded to the boundary, the caller having already wrapped to 0 a
 * submission that would pass the ring's end. DMA_RB_WPTR takes offsets
 * inside the ring only, so a submission that ends exactly at the end
 * leaves the position at 0. */
v9x_u32 v9x_eg_dma_ring_advance(v9x_u32 wptr, v9x_u32 count);

/*
 * Whether needed more dwords must wait for the engine, with outstanding
 * dwords put since it was last seen idle. The engine takes equal read and
 * write pointers for an empty ring, so a whole lap it has not begun to
 * read is never read: the reporter's A4-6210 stopped so in one 1200-row
 * copy (7 dwords a row, GitHub issue 86), the t630 in three of 1080. Idle is
 * the last fence, which the engine can write while still in the NOPs that
 * pad its submission, so one alignment unit is kept back. For every DMA
 * ring with this padding: Evergreen's, R600's, SI's and SDMA's.
 */
#define V9X_EG_DMA_RING_FULL(outstanding, needed, ring_dwords) \
    ((outstanding) + (needed) > (ring_dwords) - V9X_EG_DMA_ALIGN_DWORDS)

/* The display controller's address for a surface at offset into the
 * heap: heap_gpu + offset, refused unless the offset lies inside
 * vram_bytes, the sum does not wrap, and the address is on the 256 bytes
 * GRPH_PRIMARY_SURFACE_ADDRESS keeps (evergreen_reg.h). */
#define V9X_EG_SCANOUT_ALIGN 256ul
v9x_status v9x_eg_scanout_address(v9x_u32 heap_gpu, v9x_u32 offset,
                                  v9x_u32 vram_bytes, v9x_u32 *address);

/* Non-zero when a display controller follows D1: its CRTC_CONTROL master
 * enable and GRPH_ENABLE are set and its GRPH_PRIMARY_SURFACE_ADDRESS
 * (high, low) is D1's before the flip (d1_high, d1_low) - a cloned
 * monitor, whose address a flip must move as well. A controller reading
 * all ones is not one. */
int v9x_eg_scanout_follows(v9x_u32 crtc_control, v9x_u32 grph_enable,
                           v9x_u32 high, v9x_u32 low, v9x_u32 d1_high,
                           v9x_u32 d1_low);

/* The GPU address of VRAM's first byte, from MC_VM_FB_LOCATION: bits
 * 39:32 in *high and 31:0 in *low. INVALID_ARGUMENT when the low half is
 * above V9X_EG_FB_LOW_MAX, where the window at 240 MiB could carry into
 * the high half. */
#define V9X_EG_FB_LOW_MAX               0xef000000ul
v9x_status v9x_eg_fb_start(v9x_u32 fb_location, v9x_u32 *high,
                           v9x_u32 *low);

/* The same on a Fusion chip, whose start has MC_FUS_VM_FB_OFFSET's bits
 * too. They add less than 16 MiB, which V9X_EG_FB_LOW_MAX leaves room for. */
v9x_status v9x_eg_fusion_fb_start(v9x_u32 fb_location, v9x_u32 fus_offset,
                                  v9x_u32 *high, v9x_u32 *low);

/* Nonzero when CONFIG_MEMSIZE says there is VRAM behind the window at 240
 * MiB: a MiB count, or bytes when fusion is nonzero. A window that is not
 * the card's registers reads all ones and fails both. */
int v9x_eg_memsize_valid(v9x_u32 memsize, int fusion);

#endif
