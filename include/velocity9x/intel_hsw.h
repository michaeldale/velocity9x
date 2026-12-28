/*
 * Haswell (Gen7.5) integrated graphics: the configuration-space decode.
 *
 * Phase 1 of docs\plans\intel-haswell-bringup.md. Before any Haswell code can
 * touch the GPU it has to know where the MMIO, the GTT, the aperture and
 * the stolen memory are, and every one of those facts comes out of PCI
 * config space at 00:00.0 and 00:02.0. This header and
 * src\chipsets\intel\hsw_config.c turn those raw words into a layout. They
 * do no I/O: the words come from a V9XSURV report today and from ring 0
 * later, and the decode is host-tested against both.
 *
 * Why this is not the Gen3 code with new constants: on Gen3 the GTT has its
 * own BAR (BAR3), the stolen size is a 3-bit index into an irregular table,
 * and the aperture size is read off the BAR. Haswell folds the GTT into the
 * upper half of a 4 MB BAR0, makes the stolen size a linear 5-bit multiple
 * of 32 MB, adds a separate GTT-stolen size, and puts the aperture size in
 * MSAC. Same questions, different registers.
 *
 * Sources, all in C:\everything\claude\personal\intel driver research:
 *   - Desktop 4th Gen Core datasheet Vol 2, 328898-003: GGC (3.1.13), BDSM
 *     (3.1.34), BGSM (3.1.35), GTTMMADR (3.5.10), GMADR (3.5.11).
 *   - HSW PRM Vol 12 (PCIe config): MGGC0 at 00:02.0 50h mirrors GGC; MSAC
 *     at 00:02.0 62h.
 *   - HSW PRM Vol 5 (Memory Views): the GTT page table entry.
 * None of it has been checked against a Haswell machine. The first V9XSURV
 * report from the i5-4570 is the test; see the plan.
 */
#ifndef VELOCITY9X_INTEL_HSW_H
#define VELOCITY9X_INTEL_HSW_H

#include "velocity9x/intel16.h"
#include "velocity9x/status.h"
#include "velocity9x/types.h"

/* Config offsets. GGC lives on the host bridge (00:00.0) and is mirrored,
 * read-only, as MGGC0 on the IGD (00:02.0); the decode takes either. */
#define V9X_INTEL_HSW_CFG_GGC      ((v9x_u16)0x50u)
#define V9X_INTEL_HSW_CFG_BDSM     ((v9x_u16)0x5cu) /* 00:02.0 */
#define V9X_INTEL_HSW_CFG_HOST_BDSM ((v9x_u16)0xb0u) /* 00:00.0 */
#define V9X_INTEL_HSW_CFG_HOST_BGSM ((v9x_u16)0xb4u) /* 00:00.0 */
#define V9X_INTEL_HSW_CFG_MSAC     ((v9x_u16)0x62u) /* 00:02.0, 8 bits */

/*
 * GGC, datasheet 3.1.13. GMS (7:3) is the data-stolen size in 32 MB steps,
 * 00h to 10h; anything above 10h is undefined there and is refused here.
 * GGMS (9:8) is the GTT-stolen size: 0, 1 or 2 MB, 3 reserved. IVD (1) set
 * means the IGD does not claim VGA cycles. GGCLCK (0) is the lock.
 */
#define V9X_INTEL_HSW_GGC_LOCK       ((v9x_u16)0x0001u)
#define V9X_INTEL_HSW_GGC_IVD        ((v9x_u16)0x0002u)
#define V9X_INTEL_HSW_GGC_GMS_SHIFT  3u
#define V9X_INTEL_HSW_GGC_GMS_MASK   ((v9x_u16)0x001fu)
#define V9X_INTEL_HSW_GGC_GMS_MAX    ((v9x_u16)0x0010u)
#define V9X_INTEL_HSW_GGC_GGMS_SHIFT 8u
#define V9X_INTEL_HSW_GGC_GGMS_MASK  ((v9x_u16)0x0003u)
#define V9X_INTEL_HSW_GGC_VAMEN      ((v9x_u16)0x4000u)
#define V9X_INTEL_HSW_GMS_UNIT_BYTES ((v9x_u32)0x02000000ul) /* 32 MB */

/*
 * BDSM and BGSM: base in 31:20, lock in bit 0 (datasheet 3.1.34/3.1.35).
 * The GTT-stolen block sits immediately BELOW data-stolen: BIOS sets BGSM to
 * BDSM minus the GGMS size. (Both registers' prose cites "offset 52 bits
 * 7:4", the Gen3 location; their own field tables say 50h bits 7:3 and
 * 9:8, which is what GGC's definition says. The field tables are used.)
 */
#define V9X_INTEL_HSW_BASE_MASK ((v9x_u32)0xfff00000ul)

/*
 * GTTMMADR, datasheet 3.5.10: a 64-bit BAR claiming 4 MB, MMIO in the low
 * 2 MB and the GTT "at (GTTMMADR + 2 MB)". MEMTYP (2:1) is 10b for 64-bit.
 * GMADR, 3.5.11: 64-bit prefetchable, the CPU's linear view of graphics
 * memory through the GTT.
 */
#define V9X_INTEL_HSW_GTTMMADR_BYTES ((v9x_u32)0x00400000ul)
#define V9X_INTEL_HSW_GTT_OFFSET     ((v9x_u32)0x00200000ul)
#define V9X_INTEL_HSW_GTTMMADR_MASK  ((v9x_u32)0xffc00000ul)
#define V9X_INTEL_HSW_BAR_MEM64      ((v9x_u32)0x00000004ul)
#define V9X_INTEL_HSW_BAR_TYPE_MASK  ((v9x_u32)0x00000007ul)

/*
 * MSAC, Vol 12: LHSASH (2) and LHSASL (1) together set the aperture size.
 * 00b 128 MB, 01b 256 MB, 11b 512 MB, 10b "Illegal Programming".
 */
#define V9X_INTEL_HSW_MSAC_SIZE_SHIFT 1u
#define V9X_INTEL_HSW_MSAC_SIZE_MASK  ((v9x_u8)0x03u)

/*
 * The GTT PTE, Vol 5 "NEW Page Table Entry": one dword per 4 KB page.
 * 31:12 address 31:12; 11 cacheability control bit 3; 10:4 address 38:32,
 * "must be zero for 32 bit addresses"; 3:1 cacheability control 2:0;
 * 0 valid. Windows 98 has no physical memory above 4 GB, so a nonzero
 * extension is decoded but refused by the encoder.
 */
#define V9X_INTEL_HSW_PTE_VALID      ((v9x_u32)0x00000001ul)
#define V9X_INTEL_HSW_PTE_PAGE_MASK  ((v9x_u32)0xfffff000ul)
#define V9X_INTEL_HSW_PTE_HIGH_MASK  ((v9x_u32)0x000007f0ul)
#define V9X_INTEL_HSW_PTE_HIGH_SHIFT 4u
#define V9X_INTEL_HSW_PTE_CC3        ((v9x_u32)0x00000800ul)
#define V9X_INTEL_HSW_PTE_CC20_MASK  ((v9x_u32)0x0000000eul)
#define V9X_INTEL_HSW_PTE_BYTES      ((v9x_u32)4ul)
#define V9X_INTEL_HSW_PAGE_BYTES     ((v9x_u32)4096ul)

/*
 * Cacheability control [3:0], Vol 5's table. Only the two this driver has
 * a use for are named: UC, and WB in LLC/eLLC at the youngest age. The
 * other fourteen encodings are valid hardware values and decode as-is.
 */
#define V9X_INTEL_HSW_CACHE_UC    ((v9x_u8)0x0u)
#define V9X_INTEL_HSW_CACHE_WB_A3 ((v9x_u8)0x8u)
#define V9X_INTEL_HSW_CACHE_MASK  ((v9x_u8)0x0fu)

/* What the layout decode could not accept. Each is a reason to stop. */
#define V9X_INTEL_HSW_LAYOUT_GMS_RESERVED   ((v9x_u16)0x0001u)
#define V9X_INTEL_HSW_LAYOUT_GGMS_RESERVED  ((v9x_u16)0x0002u)
#define V9X_INTEL_HSW_LAYOUT_NO_STOLEN      ((v9x_u16)0x0004u)
#define V9X_INTEL_HSW_LAYOUT_BAR0_TYPE      ((v9x_u16)0x0008u)
#define V9X_INTEL_HSW_LAYOUT_BAR2_TYPE      ((v9x_u16)0x0010u)
#define V9X_INTEL_HSW_LAYOUT_ABOVE_4G       ((v9x_u16)0x0020u)
#define V9X_INTEL_HSW_LAYOUT_MSAC_ILLEGAL   ((v9x_u16)0x0040u)
#define V9X_INTEL_HSW_LAYOUT_GTT_TOO_SMALL  ((v9x_u16)0x0080u)
#define V9X_INTEL_HSW_LAYOUT_BGSM_MISMATCH  ((v9x_u16)0x0100u)
#define V9X_INTEL_HSW_LAYOUT_UNASSIGNED     ((v9x_u16)0x0200u)

/*
 * The engine reserve: a 4 KB BCS ring and a 4 KB status page after it, which
 * the mini-VDD maps contiguously; the HAL addresses the status page as ring +
 * ring bytes. Status dword 0 is the last sequence the blitter stored, dword
 * 1 the last the CPU submitted.
 *
 * Where it sits is decided once a boot by v9x_intel_hsw_plan_heap, at the
 * top of the stolen memory the CPU can write, and handed to the mini-VDD and
 * the HAL (docs\plans\intel-haswell-heap-beyond-16-mib.md). The fallback is
 * where Phase B1 measured it (docs\decisions\2026-10-17-haswell-phase-b1-
 * bcs-ring.md), above a 16 MiB heap: used only when the chip's layout is not
 * understood, which keeps the layout every release before 0.22 ran.
 */
#define V9X_INTEL_HSW_FALLBACK_RESERVE_OFFSET ((v9x_u32)0x01800000ul)
#define V9X_INTEL_HSW_FALLBACK_HEAP_END       ((v9x_u32)0x01000000ul)
#define V9X_INTEL_HSW_RING_BYTES     ((v9x_u32)0x00001000ul)
/*
 * Phase F2 (docs\plans\intel-haswell-direct3d.md) grew the reserve to
 * 128 KB: the BCS ring and status page as before, the RCS ring after them,
 * then the render engine's state, batch and vertices. The probe region
 * starts where this ends.
 */
/*
 * Hardware T&L, step 4 (docs\plans\hardware-tnl.md), grew it to 256 KB,
 * leaving the first 128 KB as it was and adding:
 *   - 20000h: the vertex-kernel cache, 8 slots of 8 KB, one T&L key's
 *     kernel each. The largest key builds to 7264 bytes
 *     (test_intel_hsw_vs.c), under a slot less the EU's 128-byte prefetch
 *     margin.
 *   - 30000h: per draw slot, 32 KB of T&L data (intel_hsw_pipe.h): the
 *     normals stream, then every segment's packed push constants.
 * Pixel shaders, step 5b (docs\plans\haswell-ddi8-pixel-shaders.md), grew
 * it to 320 KB, leaving the first 256 KB as it was and adding:
 *   - 40000h: the pixel-shader kernel cache, 16 slots of 4 KB, one PS 1.1
 *     program's kernel each. Step 4's kernels run 512 to 2,544 bytes; a
 *     kernel larger than a slot less the prefetch margin is refused.
 * The mini-VDD's V9X_HSW_RESERVE_BYTES and _PAGES (loader.asm) must match,
 * and so must V9XHSWMM's HSW_RCS_RING_BELOW (hsw_mmio_probe.asm), the
 * reserve less V9X_INTEL_HSW_RCS_RING_OFF; check-tree.ps1 holds all three.
 */
/* 2368 KB since 2026-12-17 (docs\decisions\2026-12-17-hd4600m-tiled-render-
 * targets.md): sixteen draw slots after the PS kernel cache, each a state
 * area, batch, vertex and T&L area (intel_hsw_pipe.h), so up to fifteen
 * batches can be queued where one could, each holding several draws. */
#define V9X_INTEL_HSW_RESERVE_BYTES  ((v9x_u32)0x00250000ul)
#define V9X_INTEL_HSW_RESERVE_PAGES  ((v9x_u32)592ul)
#define V9X_INTEL_HSW_VS_KERNEL_OFF   ((v9x_u32)0x00020000ul)
#define V9X_INTEL_HSW_VS_KERNEL_SLOT  ((v9x_u32)0x00002000ul)
/* 2026-12-22: sixteen, to 40000h: the T&L area at 30000h below is
 * unused since the pipelined slots took their own (intel_hsw_pipe.h), and
 * a vs_3_0 written out with both sides of its ifs builds large. */
#define V9X_INTEL_HSW_VS_KERNEL_SLOTS ((v9x_u32)16ul)
#define V9X_INTEL_HSW_TNL_OFF         ((v9x_u32)0x00030000ul)
#define V9X_INTEL_HSW_TNL_BYTES       ((v9x_u32)0x00010000ul)
#define V9X_INTEL_HSW_PS11_KERNEL_OFF   ((v9x_u32)0x00040000ul)
#define V9X_INTEL_HSW_PS11_KERNEL_SLOT  ((v9x_u32)0x00001000ul)
#define V9X_INTEL_HSW_PS11_KERNEL_SLOTS ((v9x_u32)16ul)
#define V9X_INTEL_HSW_RCS_RING_OFF   ((v9x_u32)0x00002000ul)
#define V9X_INTEL_HSW_STATE_OFF      ((v9x_u32)0x00004000ul)
/*
 * Kernel slots are 768 bytes, 48 of them, one per pixel-shader description
 * (v9x_intel_hsw_pipe_kernel_slot). Until 2026-10-20 they were 512 bytes,
 * 64 of them: 96 dwords after the prefetch margin, which every Direct3D
 * stage with specular and fog (112) and the largest two-unit kernel (140)
 * overflowed, so those draws were refused. The state area grew by 4 KB to
 * hold them, taken from the batch area (a draw's batch is under 2 KB).
 */
#define V9X_INTEL_HSW_STATE_BYTES    ((v9x_u32)0x0000d000ul)
#define V9X_INTEL_HSW_KERNEL_OFF     ((v9x_u32)0x00004000ul) /* in state */
#define V9X_INTEL_HSW_KERNEL_SLOT    ((v9x_u32)0x00000300ul)
#define V9X_INTEL_HSW_KERNEL_SLOTS   ((v9x_u32)48ul)
#define V9X_INTEL_HSW_BATCH_OFF      ((v9x_u32)0x00011000ul)
#define V9X_INTEL_HSW_BATCH_BYTES    ((v9x_u32)0x00001000ul)
#define V9X_INTEL_HSW_VERTEX_OFF     ((v9x_u32)0x00012000ul)
#define V9X_INTEL_HSW_VERTEX_BYTES   ((v9x_u32)0x0000e000ul)
/* Status dwords: BCS stored/submitted 0-1; RCS stored/submitted 8-9; the
 * mark the init batch ran, 10. */
/* The upper half of the 4 KiB status page stages synchronously consumed
 * GDI source pixels. The render signatures and shader tags occupy the lower half. */
#define V9X_HSW_GDI_ICON_OFFSET 0x800u
#define V9X_HSW_GDI_ICON_BYTES  0x800u
#define V9X_INTEL_HSW_STATUS_RCS_DONE   ((v9x_u32)8ul)
#define V9X_INTEL_HSW_STATUS_RCS_SENT   ((v9x_u32)9ul)
#define V9X_INTEL_HSW_STATUS_RCS_INIT   ((v9x_u32)10ul)
/* Ivy Bridge: the dword its workaround PIPE_CONTROLs write (intel_hsw_3d.h);
 * read by nothing. 12 is the HAL's crumb. */
#define V9X_INTEL_HSW_STATUS_IVB_WA     ((v9x_u32)16ul)
#define V9X_INTEL_HSW_RCS_INIT_MARK     ((v9x_u32)0x48535749ul) /* "HSWI" */

/* RCS ring registers (Vol 2c). */
#define V9X_INTEL_HSW_RCS_TAIL   ((v9x_u32)0x00002030ul)
#define V9X_INTEL_HSW_RCS_HEAD   ((v9x_u32)0x00002034ul)
#define V9X_INTEL_HSW_RCS_START  ((v9x_u32)0x00002038ul)
#define V9X_INTEL_HSW_RCS_CTL    ((v9x_u32)0x0000203cul)

/* BCS ring registers (Vol 2c) and the head/tail offset fields. */
#define V9X_INTEL_HSW_BCS_TAIL   ((v9x_u32)0x00022030ul)
#define V9X_INTEL_HSW_BCS_HEAD   ((v9x_u32)0x00022034ul)
#define V9X_INTEL_HSW_BCS_START  ((v9x_u32)0x00022038ul)
#define V9X_INTEL_HSW_BCS_CTL    ((v9x_u32)0x0002203cul)
#define V9X_INTEL_HSW_HEAD_MASK  ((v9x_u32)0x001ffffcul)
#define V9X_INTEL_HSW_TAIL_MASK  ((v9x_u32)0x001ffff8ul)
#define V9X_INTEL_HSW_CTL_ENABLE ((v9x_u32)0x00000001ul)

struct v9x_intel_hsw_ggc {
    v9x_u32 stolen_bytes;     /* GMS * 32 MB */
    v9x_u32 gtt_stolen_bytes; /* GGMS: 0, 1 or 2 MB */
    v9x_u16 gms;
    v9x_u16 ggms;
    v9x_u16 vga_disabled;     /* IVD */
    v9x_u16 locked;           /* GGCLCK */
    v9x_u16 versatile_mode;   /* VAMEN: class 048000h, not a display */
};

/* The raw words a layout is built from, as V9XSURV reports them. */
struct v9x_intel_hsw_config {
    v9x_u16 ggc;           /* 00:00.0 50h, or the 00:02.0 mirror */
    v9x_u32 bdsm;          /* 00:02.0 5Ch */
    v9x_u32 host_bgsm;     /* 00:00.0 B4h, 0 if not read */
    v9x_u32 bar0_low;      /* 00:02.0 10h */
    v9x_u32 bar0_high;     /* 00:02.0 14h */
    v9x_u32 bar2_low;      /* 00:02.0 18h */
    v9x_u32 bar2_high;     /* 00:02.0 1Ch */
    v9x_u8 msac;           /* 00:02.0 62h */
};

struct v9x_intel_hsw_layout {
    struct v9x_intel_hsw_ggc ggc;
    v9x_u32 mmio_base;
    v9x_u32 gtt_base;          /* mmio_base + 2 MB */
    v9x_u32 gtt_entries;       /* gtt_stolen_bytes / 4 */
    v9x_u32 aperture_base;
    v9x_u32 aperture_bytes;
    v9x_u32 stolen_base;       /* BDSM 31:20 */
    v9x_u32 gtt_stolen_base;   /* stolen_base - gtt_stolen_bytes */
    v9x_u16 refused;           /* V9X_INTEL_HSW_LAYOUT_* */
};

struct v9x_intel_hsw_pte {
    v9x_u32 physical_low;  /* address 31:12 */
    v9x_u8 physical_high;  /* address 38:32 */
    v9x_u8 cache;          /* cacheability control 3:0 */
    v9x_u8 valid;
};

/*
 * The seven calls below are defined in hsw_config.c, which the intel-gma
 * family compiles into its own code segment, HSWCODE, to keep _TEXT under
 * budget (docs\decisions\2026-11-04-gm45-gl40-from-a-survey.md). Their only
 * 16-bit caller, hsw_hw16.c, stays in _TEXT because it owns near
 * V9X_HW16_DEVICE entries, so every one is far. See velocity9x/intel16.h
 * for why the qualifier sits before the name.
 */
v9x_status V9X_I9XX_FAR v9x_intel_hsw_decode_ggc(
    v9x_u16 ggc, struct v9x_intel_hsw_ggc *out);

v9x_status V9X_I9XX_FAR v9x_intel_hsw_aperture_bytes(
    v9x_u8 msac, v9x_u32 *bytes);

v9x_status V9X_I9XX_FAR v9x_intel_hsw_decode_layout(
    const struct v9x_intel_hsw_config *config,
    struct v9x_intel_hsw_layout *out);

/*
 * The system-memory texture pool's layout on Haswell and Ivy Bridge
 * (docs\plans\intel-haswell-system-memory-textures.md), for the Gen3 pool
 * policy (velocity9x\i9xx_pool.h), which sizes, places and checks it
 * unchanged: stolen memory from BDSM and GMS, the aperture, the whole GTT,
 * the HAL's 64 MiB mapping, and the GTT's own stolen block (BGSM, the
 * GGMS bytes below BDSM) excluded, since no pool page may lie in it. Its
 * PTE is the Gen3 one, frame | 1: Haswell's uncached form, address bits
 * 39:32 in 11:4 being zero below 4 GiB (Phase 0 record). UNSUPPORTED for a
 * layout decode_layout refused; out is then cleared.
 */
#define V9X_INTEL_HSW_POOL_MAPPED_BYTES ((v9x_u32)0x04000000ul)
/*
 * The engine arena: a pool of the full ARENA_POOL_BYTES
 * (V9X_I9XX_POOL_BYTES) keeps its last ARENA_BYTES for the driver's own
 * streams - Direct3D 9 vertices and indices today - and publishes the rest
 * as DirectDraw's heap 1. A smaller pool is all textures. The HAL finds the
 * arena from the published size (velocity9x\intel_hsw_fetch.h). System RAM
 * already mapped rather than stolen memory, which is 32 MiB in all
 * (docs\plans\haswell-dx9-vertices-in-place.md).
 */
#define V9X_INTEL_HSW_ARENA_POOL_BYTES ((v9x_u32)0x02000000ul)
#define V9X_INTEL_HSW_ARENA_BYTES      ((v9x_u32)0x00400000ul)
#define V9X_INTEL_HSW_POOL_HEAP_BYTES(pool) \
    ((pool) == V9X_INTEL_HSW_ARENA_POOL_BYTES ? \
         (pool) - V9X_INTEL_HSW_ARENA_BYTES : (pool))
struct v9x_i9xx_pool_layout;
v9x_status V9X_I9XX_FAR v9x_intel_hsw_pool_layout(
    const struct v9x_intel_hsw_layout *layout, v9x_u32 ram_bytes,
    struct v9x_i9xx_pool_layout *out);

v9x_status V9X_I9XX_FAR v9x_intel_hsw_decode_pte(
    v9x_u32 raw, struct v9x_intel_hsw_pte *out);

/*
 * Where the DirectDraw heap ends and the engine reserve sits, from what the
 * chip says about stolen memory (docs\plans\intel-haswell-heap-beyond-16-
 * mib.md). The reserve and the probe region go at the top of the memory
 * the CPU can write, and the heap runs from the desktop up to them:
 *
 *   usable_top = min(stolen - protected, mapped, VBE's figure if any),
 *                rounded down to 64 KB
 *   reserve    = usable_top - probe region - reserve
 *   heap_end   = reserve
 *
 * protected_bytes is the top of stolen memory the CPU cannot write: the
 * top megabyte did not read back on the i5-4570 (docs\decisions\2026-10-
 * 17-haswell-phase-b1-bcs-ring.md). vbe_bytes is 0 when 4F00h said
 * nothing. Refused, with the outputs 0, when stolen, mapped or visible
 * bytes are 0, when the protected range is all of stolen memory, and when
 * the desktop leaves no heap below the reserve.
 */
#define V9X_INTEL_HSW_PROBE_REGION_BYTES ((v9x_u32)0x00010000ul)
#define V9X_INTEL_HSW_HEAP_ALIGN         ((v9x_u32)0x00010000ul)

struct v9x_intel_hsw_heap_inputs {
    v9x_u32 stolen_bytes;     /* GGC's data-stolen size */
    v9x_u32 protected_bytes;  /* top of stolen the CPU cannot write */
    v9x_u32 mapped_bytes;     /* the 16-bit driver's aperture mapping */
    v9x_u32 vbe_bytes;        /* VBE 4F00h's figure, 0 if none */
    v9x_u32 visible_bytes;    /* the mode's pitch x height */
};

struct v9x_intel_hsw_heap_plan {
    v9x_u32 usable_top;
    v9x_u32 reserve_offset;   /* V9X_INTEL_HSW_RESERVE_BYTES from here */
    v9x_u32 probe_offset;     /* the probe region, after the reserve */
    v9x_u32 heap_end;         /* exclusive */
};

/*
 * The protected top of stolen memory, from the register at MMIO 1082C0h
 * (docs\decisions\2026-10-20-haswell-stolen-layout.md). The Linux i915
 * driver reads it as GEN6_STOLEN_RESERVED: bit 0 enables it, and on the
 * i5-4570 bits 31:20 held DF100000h, the start of the megabyte that refused
 * CPU writes. Only the base is used. The low bits are i915's size and type
 * fields, which the public PRM does not describe and nothing here measured.
 *
 * Bit 0 clear: nothing protected (OK, 0), as i915 reads it. A base outside
 * stolen memory is not understood: UNSUPPORTED, and the caller keeps the
 * fallback layout.
 */
#define V9X_INTEL_HSW_STOLEN_RSVD_REG       ((v9x_u32)0x001082c0ul)
#define V9X_INTEL_HSW_STOLEN_RSVD_ENABLE    ((v9x_u32)0x00000001ul)
#define V9X_INTEL_HSW_STOLEN_RSVD_BASE_MASK ((v9x_u32)0xfff00000ul)

v9x_status V9X_I9XX_FAR v9x_intel_hsw_protected_bytes(
    v9x_u32 bdsm, v9x_u32 stolen_bytes, v9x_u32 reserved_reg,
    v9x_u32 *protected_bytes);

/*
 * The render clock (docs\decisions\2026-11-14-haswell-render-clock-
 * 400mhz.md). Nothing manages RPS, so without a request the GT stays at
 * the BIOS's 400 MHz however busy it is; the i5-4570 grants a request of
 * RP0 at once and holds it under load. One static request at engine open,
 * no interrupt-driven turbo: the driver holds forcewake for the whole
 * session, so the GT never idles down either way.
 *
 * Addresses and fields are i915's (GEN6_RP_STATE_CAP through the MCHBAR
 * mirror, GEN6_RPNSWREQ with HSW_FREQUENCY at 31:24, GEN6_RPSTAT1 with
 * HSW_CAGF at 13:7), 50 MHz a unit; the public PRM does not lay them out.
 * Ivy Bridge has the same registers and cap layout with the request one
 * bit higher, at 31:25 (GEN6_FREQUENCY), and the actual clock at 14:8
 * (GEN6_CAGF); the mini-VDD applies the chip's fields when it polls.
 *
 * v9x_intel_hsw_rps_request: RPNSWREQ for RP0 from RP_STATE_CAP (RP0 7:0,
 * RP1 15:8, RPn 23:16). UNSUPPORTED, request 0, for a cap whose RPn is 0,
 * whose fields are out of order, or whose RP0 RPSTAT1's 7-bit field could
 * not report - an asleep GT reads 0, a gone one all ones. The chip is
 * V9X_INTEL_HSW_RPS_CHIP_*, HSW_ENGINE_OPEN's values; any other is
 * INVALID_ARGUMENT, request 0.
 */
#define V9X_INTEL_HSW_RPS_CHIP_HASWELL   ((v9x_u32)0ul)
#define V9X_INTEL_HSW_RPS_CHIP_IVYBRIDGE ((v9x_u32)1ul)
/* Sandy Bridge: Ivy Bridge's fields, GEN6_FREQUENCY and GEN6_CAGF (i915
 * gen6_rps_set, intel_rps_get_cagf). */
#define V9X_INTEL_HSW_RPS_CHIP_SANDYBRIDGE ((v9x_u32)2ul)
#define V9X_INTEL_IVB_RPS_REQ_SHIFT      25
#define V9X_INTEL_HSW_RP_STATE_CAP   ((v9x_u32)0x00145998ul)
#define V9X_INTEL_HSW_RPNSWREQ       ((v9x_u32)0x0000a008ul)
#define V9X_INTEL_HSW_RPSTAT1        ((v9x_u32)0x0000a01cul)
#define V9X_INTEL_HSW_RPS_MHZ_UNIT   ((v9x_u32)50ul)
#define V9X_INTEL_HSW_RPS_REQ_SHIFT  24
#define V9X_INTEL_HSW_RPS_REQ_MASK   ((v9x_u32)0xfful)
#define V9X_INTEL_HSW_RPS_CAGF_SHIFT 7
#define V9X_INTEL_HSW_RPS_CAGF_MASK  ((v9x_u32)0x7ful)
#define V9X_INTEL_IVB_RPS_CAGF_SHIFT 8

v9x_status V9X_I9XX_FAR v9x_intel_hsw_rps_request(v9x_u32 chip,
                                                  v9x_u32 rp_state_cap,
                                                  v9x_u32 *request);
v9x_u32 V9X_I9XX_FAR v9x_intel_hsw_rps_actual_mhz(v9x_u32 rpstat1);
/* Ivy Bridge's actual clock, GEN6_CAGF at 14:8 (i915 intel_rps_get_cagf),
 * the same 50 MHz unit. */
v9x_u32 V9X_I9XX_FAR v9x_intel_hsw_ivb_rps_actual_mhz(v9x_u32 rpstat1);
v9x_u32 V9X_I9XX_FAR v9x_intel_hsw_rps_request_mhz(v9x_u32 rpnswreq);

/*
 * The DRAM clock the memory controller was trained at, from MC_BIOS_REQ
 * and MC_BIOS_DATA through the MCHBAR mirror in GTTMMADR (i915's
 * MCHBAR_MIRROR_BASE_SNB, 140000h, plus MCHBAR 5E00h and 5E04h). The
 * request's 3:0 is the ratio asked for and bit 4 the reference: set
 * 100 MHz, clear 133.33 MHz; the data's 3:0 is the ratio granted.
 * coreboot's Haswell native_raminit (init_mpll.c) writes and checks them
 * the same way. The clock is ratio x reference: DDR3-1600 is an 800 MHz
 * clock, ratio 6 at 133.33 or 8 at 100.
 *
 * Returns kHz, or 0 unless the request has nothing above bit 4, the data
 * is not all ones, the granted ratio is the one requested, and the ratio
 * is one a Haswell controller trains (7-12 at 100 MHz, 3-10 at 133.33:
 * DDR3-1066 to DDR3-2400 and DDR3-800 to DDR3-2666). Contributed by sdz
 * (GitHub PR 52); the i5-4570 reads it in
 * docs\decisions\2026-12-14-haswell-memory-clock.md.
 */
#define V9X_INTEL_HSW_MC_BIOS_REQ    ((v9x_u32)0x00145e00ul)
#define V9X_INTEL_HSW_MC_BIOS_DATA   ((v9x_u32)0x00145e04ul)
v9x_u32 V9X_I9XX_FAR v9x_intel_hsw_memory_khz(v9x_u32 request,
                                              v9x_u32 data);

/*
 * Ivy Bridge's pair, at the same MCHBAR offsets: the reference is bit 8 of
 * the request, not bit 4 (coreboot's Sandy/Ivy Bridge raminit sets 100h
 * for the 100 MHz reference), and the rest is Haswell's.
 */
v9x_u32 V9X_I9XX_FAR v9x_intel_hsw_ivb_memory_khz(v9x_u32 request,
                                              v9x_u32 data);

v9x_status V9X_I9XX_FAR v9x_intel_hsw_plan_heap(
    const struct v9x_intel_hsw_heap_inputs *in,
    struct v9x_intel_hsw_heap_plan *out);

v9x_status V9X_I9XX_FAR v9x_intel_hsw_encode_pte(
    v9x_u32 physical, v9x_u8 cache, v9x_u32 *raw);

#endif
