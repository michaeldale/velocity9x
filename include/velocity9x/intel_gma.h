/* Intel Gen3 policy and read-only MMIO fingerprint decoding. */
#ifndef VELOCITY9X_INTEL_GMA_H
#define VELOCITY9X_INTEL_GMA_H

#include "velocity9x/backend.h"
#include "velocity9x/intel16.h"

#define V9X_PCI_VENDOR_INTEL             ((v9x_u16)0x8086u)
#define V9X_PCI_DEVICE_GMA950_945GSE     ((v9x_u16)0x27aeu)
/* The same GMA 950 in the laptop 945GM/GMS and 940GML/943GML, and in the
 * desktop 945G/GZ/GC, function 0. From the Linux tables; not surveyed, not
 * run (docs\decisions\2026-12-15-eleven-sibling-ids-claimed-unrun.md). */
#define V9X_PCI_DEVICE_GMA950_945GM      ((v9x_u16)0x27a2u)
#define V9X_PCI_DEVICE_GMA950_945G       ((v9x_u16)0x2772u)
/*
 * The 915GM's GMA 900, function 0. Same Gen3 command set as the 945; claimed
 * from a DOS survey only (docs\decisions\2026-10-08-intel-915gm-gma900-
 * support.md), with no 915 in the fleet.
 */
#define V9X_PCI_DEVICE_GMA900_915GM      ((v9x_u16)0x2592u)
/* The same GMA 900 in the desktop 915G, 915GV and 910GL, function 0. From
 * one DOS survey; not run
 * (docs\decisions\2026-12-15-915gv-gma900-2582-alias.md). */
#define V9X_PCI_DEVICE_GMA900_915G       ((v9x_u16)0x2582u)
/*
 * Pineview's GMA 3150 on the Atom N4xx/N5xx, function 0. A G33-class Gen3
 * part: the 945's command set and mip layout (Mesa sets is_i945 for it), its
 * own display watermarks. Measured at tier-0 on TOMMO33
 * (docs\decisions\2026-10-20-pineview-tommo33-tier0.md).
 */
#define V9X_PCI_DEVICE_GMA3150_PNV       ((v9x_u16)0xa011u)
/*
 * The G33/G31's GMA 3100, function 0: Gen3, the 945's command set and mip
 * layout (gallium sets is_i945 for G33_G), FW_BLC watermarks as the 945's
 * (i915 runs i9xx_update_wm for it, not Pineview's). BAR2/BAR3 as the 945's.
 * From one DOS survey only; not run (docs\decisions\2026-10-26-g33-gma3100-
 * from-a-survey.md).
 */
#define V9X_PCI_DEVICE_GMA3100_G33       ((v9x_u16)0x29c2u)
/*
 * The GM965's GMA X3100, function 0: Gen4. The Gen3 2D path's commands
 * (XY_COLOR_BLT, XY_SRC_COPY_BLT, MI_FLUSH, MI_STORE_DATA_INDEX) carry over;
 * its GTT lives in BAR0 rather than BAR3, its plane flips through DSPSURF,
 * and its 3D pipeline is not Gen3's at all, so it is claimed for 2D only.
 * Measured on TOMMOHP (docs\decisions\2026-10-20-gm965-tommohp-tier0-and-
 * mmio.md).
 */
#define V9X_PCI_DEVICE_GMA_X3100_GM965   ((v9x_u16)0x2a02u)
/*
 * G4x, function 0: the G45's GMA X4500 and the Q45's GMA 4500. The GM965's
 * path with the GTT at BAR0 + 2 MiB, as Ironlake's (Linux 6.6 intel-gtt.c
 * takes IS_G4X down i9xx_setup()'s case 5). From two DOS surveys only; not
 * run (docs\decisions\2026-10-23-g4x-gma4500-from-surveys.md).
 */
#define V9X_PCI_DEVICE_GMA_X4500_G45     ((v9x_u16)0x2e22u)
#define V9X_PCI_DEVICE_GMA4500_Q45       ((v9x_u16)0x2e12u)
/* The G45's alias, the G41's GMA X4500: the same G4x GT, two 64-bit BARs
 * and an "Eaglelake" BIOS, from one DOS survey (GitHub issue 34,
 * docs\decisions\2026-11-28-g41-gma-x4500-from-a-survey.md); not run. */
#define V9X_PCI_DEVICE_GMA_X4500_G41     ((v9x_u16)0x2e32u)
/*
 * G4x mobile (Cantiga), function 0: the GM45's, GS45's and GL40's GMA
 * 4500MHD. The G45's path, on the G45's BAR layout and Linux grouping the
 * GM45 with the G45 (not re-read). From one DOS survey (an HP t5740,
 * GitHub issue 22); not run
 * (docs\decisions\2026-11-04-gm45-gl40-from-a-survey.md).
 */
#define V9X_PCI_DEVICE_GMA4500MHD_GM45   ((v9x_u16)0x2a42u)
/*
 * Ironlake desktop (Clarkdale) HD Graphics, function 0: Gen5. The GM965's
 * 2D path carries over - blits on the render ring, no blitter ring before
 * Gen6 - with the GTT at BAR0 + 2 MiB instead of + 512 KiB (Linux 6.6
 * intel-gtt.c, i9xx_setup() case 5), and the display split across the CPU
 * and the PCH. Measured read-only on W9QI2F4F
 * (docs\decisions\2026-10-22-ironlake-gen5-read-only-mmio.md).
 */
#define V9X_PCI_DEVICE_HD_ILK            ((v9x_u16)0x0042u)
/* Its alias, Ironlake mobile (Arrandale): the same Gen5 GT, BARs and GGC
 * (0380) behind an LVDS panel, from one DOS survey (GitHub issue 28,
 * docs\decisions\2026-11-19-ironlake-mobile-0046-from-a-survey.md). */
#define V9X_PCI_DEVICE_HD_ILK_M          ((v9x_u16)0x0046u)
/*
 * Haswell GT2 desktop, HD Graphics 4600: Gen7.5, none of the Gen3 command
 * set, register layout or verbs (src\chipsets\intel\hsw\hsw_hw16.c). Measured
 * on the i5-4570 (docs\decisions\2026-10-17-haswell-phase-b1-bcs-ring.md).
 */
#define V9X_PCI_DEVICE_HD4600_HSW        ((v9x_u16)0x0412u)
/* Its alias, Haswell GT2 desktop as HD Graphics 4400: bound on a DOS survey,
 * not run (docs\decisions\2026-10-23-haswell-hd4400-041e-alias.md). */
#define V9X_PCI_DEVICE_HD4400_HSW        ((v9x_u16)0x041Eu)
/* And Haswell GT2 mobile, HD Graphics 4600 in a laptop: a VOGONS user ran
 * 1.6.0 on a Dell Precision M4800 with only this id added to the INF, not
 * run here (docs\decisions\2026-12-13-haswell-mobile-0416-alias.md). */
#define V9X_PCI_DEVICE_HD4600M_HSW       ((v9x_u16)0x0416u)
/* And Haswell GT1 in the low-power U and Y parts, sold as plain "HD
 * Graphics": the HD 4600's path with GT1's vertex thread limit, from one
 * DOS survey (GitHub issue 80), not run
 * (docs\decisions\2026-12-23-haswell-ult-gt1-0a0e.md). */
#define V9X_PCI_DEVICE_HD_HSW_ULT_GT1    ((v9x_u16)0x0A0Eu)
/*
 * Ivy Bridge GT2 desktop, HD Graphics 4000: Gen7, on the Haswell path for
 * 2D (the same BAR layout, GTT and BCS ring), with Ivy Bridge's forcewake
 * (docs\decisions\2026-10-21-ivybridge-gt-forcewake.md). Measured on
 * W9QI4E14 (docs\plans\intel-ivybridge-gen7.md).
 */
#define V9X_PCI_DEVICE_HD4000_IVB        ((v9x_u16)0x0162u)
/* Its alias, Ivy Bridge GT2 mobile: the same GT behind an LVDS panel
 * (docs\plans\intel-ivybridge-mobile-0166.md). */
#define V9X_PCI_DEVICE_HD4000M_IVB       ((v9x_u16)0x0166u)
/* Ivy Bridge GT1 desktop, HD Graphics 2500: the HD 4000's path with GT1's
 * thread limits, from one DOS survey (GitHub issue 29,
 * docs\decisions\2026-11-20-ivybridge-gt1-hd2500.md). */
#define V9X_PCI_DEVICE_HD2500_IVB        ((v9x_u16)0x0152u)
/* The same GT1 in laptops, sold as plain "HD Graphics" (Pentium 2020M):
 * claimed from one DOS survey, not run
 * (docs\decisions\2026-12-31-ivybridge-gt1-mobile-0156.md). */
#define V9X_PCI_DEVICE_HD_IVB_GT1M       ((v9x_u16)0x0156u)
/* Ivy Bridge's GT1 parts: every place that caps threads or picks GT1's
 * workarounds asks this, so no id gets one without the other. */
#define V9X_INTEL_IS_IVB_GT1(device) \
    ((device) == V9X_PCI_DEVICE_HD2500_IVB || \
     (device) == V9X_PCI_DEVICE_HD_IVB_GT1M)
/*
 * Sandy Bridge GT2 desktop, HD Graphics 3000: Gen6, on the Haswell path for
 * 2D with Gen6's forcewake, no Direct3D (docs\plans\intel-sandybridge-gen6.md).
 */
#define V9X_PCI_DEVICE_HD3000_SNB        ((v9x_u16)0x0112u)
/* Its alias, the other Sandy Bridge GT2 desktop id (i915's
 * INTEL_SNB_D_GT2_IDS), claimed without a survey:
 * docs\decisions\2026-11-20-bus-siblings-claimed-unrun.md. */
#define V9X_PCI_DEVICE_HD3000_SNB_0122   ((v9x_u16)0x0122u)
/* Its mobile alias, claimed from GitHub issue 96 and not run:
 * docs\decisions\2026-12-29-hd3000-mobile-0126-claimed-unrun.md. */
#define V9X_PCI_DEVICE_HD3000_SNB_0126   ((v9x_u16)0x0126u)

#define V9X_I9XX_MMIO_BYTES              ((v9x_u32)0x00080000ul)
#define V9X_I9XX_GTT_BYTES               ((v9x_u32)0x00040000ul)
#define V9X_I9XX_GTT_ENTRY_COUNT         ((v9x_u32)65536ul)
#define V9X_I9XX_GTT_PAGE_BYTES          ((v9x_u32)4096ul)
/*
 * The reserve is carved from the TOP of the VBE-reported region, so growing it
 * moves its base downward into memory the Phase 2 inventory already proved
 * backed and linear - it does not extend past anything. It went from 128 KiB
 * to 1 MiB at Phase 5, because a true 640x480x16 render target does not fit in
 * 128 KiB (docs\plans\intel-gma950-phase5.md step 2). No PTE is written.
 *
 * Changing this moves every offset below it AND the literals in
 * src\minivdd32\loader.asm that pin the single tested machine's addresses,
 * including the Phase 4 execution CRC, whose BLT destination is inside the
 * reserve. Those are asserted against this constant by the host tests and by
 * check-intel-ring-plan.ps1; none of them derives it independently.
 */
#define V9X_I9XX_GTT_RESERVE_BYTES       ((v9x_u32)0x00100000ul)
#define V9X_I9XX_RING_BYTES              ((v9x_u32)0x00010000ul)
#define V9X_I9XX_SANDBOX_PAGE_BYTES      ((v9x_u32)0x00001000ul)
#define V9X_I9XX_RING_GUARD_BYTES        ((v9x_u32)8ul)
/*
 * Where Phase 5 and Phase 6 stage their streams, 4 KiB into the ring and
 * clear of the ten dwords Phase 4 stages at zero.
 *
 * loader.asm carries the same value as V9X_I9XX_P5_RING_OFFSET and
 * check-tree asserts the two agree. It is needed on this side because the
 * submission BOUNDARIES are computed here, and whether one is qword aligned
 * depends on this base as much as on the dword count - a test that checked
 * only the count would keep passing if this moved to an odd multiple of four.
 */
#define V9X_I9XX_P5_RING_OFFSET          ((v9x_u32)0x00001000ul)

/*
 * Phase 5's render target: 640x480 at 16 bpp, RGB565, linear.
 *
 * The pitch is bytes per row and must be a multiple of 4, because
 * _3DSTATE_BUF_INFO encodes it as BUF_3D_PITCH(x) = ((x)/4)<<2 and the low two
 * bits are discarded (docs\decisions\2026-09-14-intel-gen3-3d-packet-audit.md
 * section 4). 1280 satisfies that with no padding.
 */
#define V9X_I9XX_TARGET_WIDTH            ((v9x_u32)640ul)
#define V9X_I9XX_TARGET_HEIGHT           ((v9x_u32)480ul)
#define V9X_I9XX_TARGET_PITCH            ((v9x_u32)1280ul)
#define V9X_I9XX_TARGET_BYTES            ((v9x_u32)0x00096000ul)

/*
 * The Phase 6 texture: 32x32 RGB565, linear, one page.
 *
 * Four texels would be the smallest thing that tests addressing in both
 * axes, but the texture is painted by the GPU and XY_COLOR_BLT works in
 * dwords - it cannot usefully paint a single texel. So it is a 2x2 grid of
 * 16x16 BLOCKS, which is the same experiment at a size the blitter can
 * express: four quadrants, four colours, and a probe in each says whether
 * (u,v) reached the texel it names.
 *
 * 32 rows of 64 bytes is 2048, so it fits one page with room, and the four
 * quadrant blits between them cover it exactly - the last one ends on the
 * final byte, which makes the builder's bounds check tight rather than
 * generous.
 */
#define V9X_I9XX_TEXTURE_WIDTH           ((v9x_u32)32ul)
#define V9X_I9XX_TEXTURE_HEIGHT          ((v9x_u32)32ul)
#define V9X_I9XX_TEXTURE_PITCH           ((v9x_u32)64ul)
#define V9X_I9XX_TEXTURE_BYTES           ((v9x_u32)2048ul)

/*
 * The DEPTH buffer: 640 wide, 256 tall, at the render target's pitch.
 *
 * Not the target's height, and the reason is arithmetic rather than taste.
 * The reserve is 1 MiB and the ring, HWS, scratch, target, texture and their
 * guards leave 0x55000 bytes. A full 640x480 16-bit depth buffer is 0x96000.
 * It does not fit, and growing the reserve would move a boundary that two
 * cold-boot GTT captures and the loader all agree on.
 *
 * The PITCH matches the target's, deliberately. Depth is addressed as
 * base + y * pitch + x * 2, so at this pitch any x inside the drawing
 * rectangle is inside a row and only Y needs bounding - one invariant, on
 * one coordinate, which the builder and the decoder can both state. A
 * narrower pitch would have made it two.
 *
 * Every depth scene's geometry must therefore stay above y = 256. The
 * builder refuses a vertex below it rather than trusting the scene table.
 */
#define V9X_I9XX_DEPTH_WIDTH             ((v9x_u32)640ul)
#define V9X_I9XX_DEPTH_HEIGHT            ((v9x_u32)256ul)
#define V9X_I9XX_DEPTH_PITCH             ((v9x_u32)1280ul)
#define V9X_I9XX_DEPTH_BYTES             ((v9x_u32)0x00050000ul)
/*
 * The hardware cursor's 64x64 ARGB image (velocity9x\i9xx_cursor.h): the
 * reserve's last 16 KiB, above the depth buffer's guard page, where the
 * layout ended with 0x4000 bytes unused. Four whole pages, page aligned, as
 * a physical cursor base must be (i915: 4 KiB on i915/i945). The layout's
 * bound in i9xx_ring.c keeps everything else below it.
 */
#define V9X_I9XX_CURSOR_IMAGE_BYTES      ((v9x_u32)0x00004000ul)
#define V9X_I9XX_CURSOR_RESERVE_OFFSET \
    (V9X_I9XX_GTT_RESERVE_BYTES - V9X_I9XX_CURSOR_IMAGE_BYTES)
/*
 * The clear value: FAR, so a first draw at any depth passes a LESS test.
 *
 * 0xFFFF doubled into a dword, because the clear is an XY_COLOR_BLT and the
 * blit fills in dwords - two 16-bit depth values share one. Mesa packs a
 * 16-bit depth clear exactly this way (i915_clear.c: `(packed & 0xffff) |
 * (packed << 16)`), which is the same reason the texture quadrants and the
 * render-target fill are doubled dwords.
 */
#define V9X_I9XX_DEPTH_CLEAR_VALUE       ((v9x_u32)0x0000fffful)
#define V9X_I9XX_DEPTH_CLEAR_DWORD       ((v9x_u32)0xfffffffful)
/* One quadrant, in texels. The blit takes its width in DWORDS, which is half
 * this at 16 bpp. */
#define V9X_I9XX_TEXTURE_BLOCK           ((v9x_u32)16ul)

/* Phase 4's complete command allowlist.  These values are intentionally
 * exact: the decoder rejects even a known opcode carrying unreviewed bits. */
#define V9X_I9XX_MI_NOOP                 ((v9x_u32)0x00000000ul)
#define V9X_I9XX_MI_FLUSH                ((v9x_u32)0x02000000ul)
/*
 * MI_FLUSH with bit 0, MI_READ_FLUSH in i915_reg.h (FLUSH_MAP_CACHE in
 * Mesa's i915): the render cache is written back AND the map (texture)
 * cache is invalidated. The bare flush leaves the texture cache alone, so
 * texels the CPU rewrote through the aperture can be sampled stale.
 */
#define V9X_I9XX_MI_FLUSH_READ           ((v9x_u32)0x02000001ul)
/*
 * MI_STORE_DWORD_IMM with MI_MEM_VIRTUAL (bit 22: the address is a graphics
 * address through the GTT, the 945 form), length 2: FOUR dwords - header,
 * a reserved dword of zero, graphics address, data. igt's intel_reg.h
 * defines MI_STORE_DWORD_IMM as (0x20 << 23) | 2 and gem_storedw_loop emits
 * header | 1 << 22, 0, address, data for every part before gen8. intel81
 * hard-locked on the three-dword form (header, address, data): the parser
 * took the address as the reserved dword and the data as the address.
 * The store is pipelined behind the rendering ahead of it, so a value that
 * has arrived in memory says the drawing before it is finished; the ring
 * head reaching the tail says only that the parser has consumed the
 * commands. The breadcrumb lives in the reserve's status page, which
 * nothing else uses (HWS_PGA was never programmed; intel80 reads the BIOS
 * value), at this offset from the ring start.
 */
#define V9X_I9XX_MI_STORE_DWORD_IMM      ((v9x_u32)0x10400002ul)
#define V9X_I9XX_MI_STORE_DWORD_IMM_DWORDS 4ul
/*
 * Which length this part wants for MI_STORE_DWORD_IMM is NOT established
 * (review H3): i915 v4.4's i915_reg.h has MI_STORE_DWORD_IMM at length 1 and
 * a separate _GEN4 form at length 2, while igt emits length 2 with the
 * virtual bit for everything before gen8. intel81 (length 1, wrong address)
 * locked; intel82 (length 2, right address) never landed. Neither run
 * separates the command's length from its other faults. The constants stay
 * for the record; the decoder accepts neither form and the runtime emits
 * neither.
 */
/*
 * MI_STORE_DWORD_INDEX, length 1: three dwords - header, byte offset into
 * the hardware status page (a dword index shifted left 2), data. This is
 * how i915 v4.4 marks a request complete on gen2 to gen5
 * (i9xx_add_request: MI_STORE_DWORD_INDEX, I915_GEM_HWS_INDEX << 2, seqno).
 * The status page is the physical page HWS_PGA names; on gen3 i915 gives it
 * a physical (not GTT) page. intel82: 2,458 MI_STORE_DWORD_IMM stores with
 * the virtual bit to a GTT address, none of which arrived, with the ring
 * head at the tail every time and the memory uncached by MTRR - so on this
 * part, by this path, that form does not write where it is told, and the
 * status page mechanism replaces it.
 */
#define V9X_I9XX_MI_STORE_DWORD_INDEX    ((v9x_u32)0x10800001ul)
#define V9X_I9XX_MI_STORE_DWORD_INDEX_DWORDS 3ul
/* The breadcrumb dword: byte 0x80 of the reserve's status page, which is
 * RING_BYTES past the ring (i915's HWS index 0x20, kept for the record; the
 * page is no longer given to HWS_PGA). */
#define V9X_I9XX_HWS_BREADCRUMB_BYTE     ((v9x_u32)0x00000080ul)
#define V9X_I9XX_BREADCRUMB_FROM_RING    (V9X_I9XX_RING_BYTES + 0x800ul)
/*
 * The Gen3 page flip through the ring, i915_reg.h: MI_DISPLAY_FLIP_I915 =
 * MI_INSTR(0x14, 1) = (0x14 << 23) | 1, three dwords - command, pitch,
 * base; the plane in bits 21:20. The flip pends until the display takes
 * it at the retrace, and ISR (0x020ac) holds a per-plane flip-pending bit
 * meanwhile: I915_DISPLAY_PLANE_A_FLIP_PENDING_INTERRUPT is bit 11 and
 * PLANE_B is bit 10 (i915_reg.h v4.4 lines 1979 and 1981). The first cut
 * of this driver used bits 2 and 6, which are MI_WAIT_FOR_EVENT's operand
 * bits for the same planes and not status at all; intel71 declared every
 * flip done at once because of it. A plain DSPADDR write sets the same
 * pending bit (i915: "an MMIO update of the plane base pointer will also
 * generate a page-flip completion irq"), so both flip paths wait on it.
 * docs\decisions\2026-09-18-intel-gen3-page-flip-audit.md.
 */
#define V9X_I9XX_MI_DISPLAY_FLIP_I915    ((v9x_u32)0x0a000001ul)
#define V9X_I9XX_MI_DISPLAY_FLIP_PLANE_SHIFT 20
#define V9X_I9XX_REG_ISR                 ((v9x_u32)0x000020acul)
/*
 * ECOSKPD, and the one bit of it that matters here.
 *
 * On Gen3 - and only Gen3 - the hardware DECLARES what its flip-pending
 * interrupt means. i915 reads this at init: with ECO_FLIP_DONE set, the
 * IIR/ISR "flip pending" bit means the flip is DONE; with it clear, the bit
 * means the flip is merely queued and completion arrives at the vblank
 * instead (drm/i915 "gen3 page flipping fixes", ECOSKPD 0x021D0 bit 0).
 *
 * This driver has never read it, and has spent intel71, intel72 and
 * intel86 concluding that the flip-pending bit is never set - across 795
 * and then 605 flips, with the bits i915 itself uses,
 * DISPLAY_PLANE_FLIP_PENDING(plane) = 1 << (11 - plane), so plane A is bit
 * 11 and plane B bit 10. The bits and the register were right. What was
 * never established is which of the two meanings this part declares, which
 * is what this reads.
 */
#define V9X_I9XX_REG_ECOSKPD             ((v9x_u32)0x000021d0ul)
/*
 * PIPESTAT, and the one bit read from it.
 *
 * Bit 31 is the display FIFO underrun status: the scanout ran out of data
 * part way down a frame. It is STICKY - set by the hardware, cleared only
 * by writing a one back - and on GMCH parts there is no underrun interrupt
 * at all, only this indication, which is why nothing has ever noticed one.
 *
 * It matters here because an underrun puts a frame on the panel whose top
 * is right and whose remainder is not, which is the shape of the flicker
 * this driver has been chasing through the flip path for two days, and
 * because it depends on memory bandwidth rather than on presentation -
 * which would explain a fault that concentrates in heavy parts of a scene
 * and that no flip instrument can see.
 *
 * Sticky is the problem, not the feature. A bit set by the boot or by a
 * mode change stays set, so accumulating it across a run says only "at
 * some point since power-on", which every capture would report and which
 * answers nothing about gameplay - and this driver changes mode before the
 * game starts, so it would almost always be set already (review of
 * 3f23cfa).
 *
 * So the status is read ONCE before anything else, kept as the baseline,
 * and then cleared to open a measurement boundary. The clear is i915's
 * idiom (i9xx_check_fifo_underruns): keep the upper half, which carries
 * the interrupt ENABLES, write a one to the underrun status to clear it,
 * and write zeros to the lower half, where a zero leaves a
 * write-one-to-clear status bit alone.
 *
 *     write((read() & 0xffff0000) | PIPESTAT_FIFO_UNDERRUN)
 *
 * This is the one write this driver makes to PIPESTAT, it happens once per
 * session at the first flip - which is after the game's own mode set, so
 * the boundary excludes boot and mode-change underruns - and everything
 * after it is a fresh underrun.
 */
#define V9X_I9XX_PIPESTAT_ENABLE_MASK    ((v9x_u32)0xffff0000ul)
/*
 * The display watermarks, which are what an underrun is usually about.
 *
 * The scanout fetches into a FIFO ahead of the beam, and these set how full
 * it must be kept and how much memory latency the arbiter should assume. Set
 * for too little margin, the FIFO empties part way down a frame and the
 * remainder of the picture is lost - which is the shape of the flicker, and
 * intel90 measured PIPESTAT bit 31 setting on the live pipe.
 *
 * This driver has never programmed them. It sets modes through the VBE BIOS,
 * so whatever is here is what the BIOS left, and the question is whether
 * that is right for the mode the game ends up in. i915 computes them from
 * the mode instead (i9xx_update_wm), which is the comparison to make.
 *
 * FW_BLC and FW_BLC2 carry the per-plane watermark and burst values on
 * i915/i945. FW_BLC_SELF exists from 915 and carries a 945-only
 * self-refresh enable at bit 15: self-refresh lets the display stop
 * fetching entirely, and enabled under a load it was not sized for is
 * another way to starve. Read only, and interpreted in the report rather
 * than here.
 */
/* The FIFO partition between the planes: plane B starts at bits 15:9
 * and plane C at 22:16, so plane A's size is B's start and plane B's
 * is the difference. It is the size the watermark arithmetic needs
 * and the one input intel92 was missing. */
#define V9X_I9XX_REG_DSPARB              ((v9x_u32)0x00070030ul)
#define V9X_I9XX_REG_FW_BLC              ((v9x_u32)0x000020d8ul)
#define V9X_I9XX_REG_FW_BLC2             ((v9x_u32)0x000020dcul)
#define V9X_I9XX_REG_FW_BLC_SELF         ((v9x_u32)0x000020e0ul)
#define V9X_I9XX_FW_BLC_SELF_EN          ((v9x_u32)0x00008000ul)
#define V9X_I9XX_REG_PIPEA_STAT          ((v9x_u32)0x00070024ul)
#define V9X_I9XX_REG_PIPEB_STAT          ((v9x_u32)0x00071024ul)
#define V9X_I9XX_PIPESTAT_FIFO_UNDERRUN  ((v9x_u32)0x80000000ul)
#define V9X_I9XX_ECO_FLIP_DONE           ((v9x_u32)0x00000001ul)
#define V9X_I9XX_ISR_PLANE_A_FLIP_PENDING ((v9x_u32)0x00000800ul)
#define V9X_I9XX_ISR_PLANE_B_FLIP_PENDING ((v9x_u32)0x00000400ul)
/* Command, pitch, base, and a NOOP so the tail stays qword aligned. */
#define V9X_I9XX_FLIP_STREAM_DWORDS      ((v9x_u32)4ul)
#define V9X_I9XX_XY_COLOR_BLT            ((v9x_u32)0x54300004ul)
#define V9X_I9XX_BLT_ROP_PATCOPY         ((v9x_u32)0x00f00000ul)
#define V9X_I9XX_BLT_DEPTH_32            ((v9x_u32)0x03000000ul)
#define V9X_I9XX_PHASE4                  ((v9x_u16)4u)
/*
 * Phase 5 is a separate arm phase, not a flag on Phase 4. The whole
 * purpose is that a token authorising a blitter fill cannot authorise a
 * 3D draw: the 2026-09-13 risk decision opens the errata gate for Phase 4
 * specifically, on an argument about minimal processor-to-graphics
 * interaction that does not transfer to a triangle.
 */
#define V9X_I9XX_PHASE5                  ((v9x_u16)5u)
/*
 * Phase 6 is a separate arm phase again, for the reason Phase 5 was separate
 * from Phase 4: a token authorising ONE draw cannot authorise five. The
 * 2026-09-16 errata amendment bounds a boot at five independent draws, and
 * that bound is a different risk assessment from the one that opened Phase 5.
 */
#define V9X_I9XX_PHASE6                  ((v9x_u16)6u)
#define V9X_I9XX_ARM_TOKEN_MAX           ((v9x_u16)63u)

#define V9X_I9XX_ARM_REJECT_NONE         ((v9x_u16)0u)
#define V9X_I9XX_ARM_REJECT_DISABLED     ((v9x_u16)1u)
#define V9X_I9XX_ARM_REJECT_SAFE_MODE    ((v9x_u16)2u)
#define V9X_I9XX_ARM_REJECT_ERRATA       ((v9x_u16)3u)
#define V9X_I9XX_ARM_REJECT_IDENTITY     ((v9x_u16)4u)
#define V9X_I9XX_ARM_REJECT_PHASE        ((v9x_u16)5u)
#define V9X_I9XX_ARM_REJECT_TOKEN        ((v9x_u16)6u)
#define V9X_I9XX_ARM_REJECT_CRC          ((v9x_u16)7u)
/* Pure Phase 4 sequence gate. A step is recorded only after its work and
 * diagnostic flush complete; timeout/misordering permanently poisons it. */
#define V9X_I9XX_P4_PREFLIGHT            ((v9x_u16)1u)
#define V9X_I9XX_P4_INTENT               ((v9x_u16)2u)
#define V9X_I9XX_P4_STAGE                ((v9x_u16)3u)
#define V9X_I9XX_P4_PRE_SNAPSHOT         ((v9x_u16)4u)
#define V9X_I9XX_P4_PROGRAM              ((v9x_u16)5u)
#define V9X_I9XX_P4_PROBE_DRAINED        ((v9x_u16)6u)
#define V9X_I9XX_P4_WRAP_DRAINED         ((v9x_u16)7u)
#define V9X_I9XX_P4_REPROBE_DRAINED      ((v9x_u16)8u)
#define V9X_I9XX_P4_BLT_DRAINED          ((v9x_u16)9u)
#define V9X_I9XX_P4_VERIFY              ((v9x_u16)10u)
#define V9X_I9XX_P4_TEARDOWN            ((v9x_u16)11u)
#define V9X_I9XX_P4_POST_SNAPSHOT        ((v9x_u16)12u)
#define V9X_I9XX_PIPE_COUNT              ((v9x_u16)2u)
#define V9X_I9XX_PIPE_NONE               ((v9x_u16)0xffffu)
#define V9X_I9XX_SNAPSHOT_DWORDS         ((v9x_u16)20u)

#define V9X_I9XX_PIPECONF_ENABLE         ((v9x_u32)0x80000000ul)
#define V9X_I9XX_DSPCNTR_ENABLE          ((v9x_u32)0x80000000ul)
#define V9X_I9XX_DSPCNTR_FORMAT_MASK     ((v9x_u32)0x3c000000ul)
#define V9X_I9XX_DSPCNTR_PIPE_MASK       ((v9x_u32)0x03000000ul)
#define V9X_I9XX_RING_CTL_VALID          ((v9x_u32)0x00000001ul)
#define V9X_I9XX_RING_POINTER_MASK       ((v9x_u32)0x001ffff8ul)

#define V9X_I9XX_FP_STABLE               ((v9x_u16)0x0001u)
#define V9X_I9XX_FP_NONTRIVIAL           ((v9x_u16)0x0002u)
#define V9X_I9XX_FP_LIVE_PIPE            ((v9x_u16)0x0004u)
#define V9X_I9XX_FP_TIMING_VALID         ((v9x_u16)0x0008u)
#define V9X_I9XX_FP_SOURCE_MATCH         ((v9x_u16)0x0010u)
#define V9X_I9XX_FP_PLANE_MATCH          ((v9x_u16)0x0020u)
#define V9X_I9XX_FP_RING_QUIESCENT       ((v9x_u16)0x0040u)
#define V9X_I9XX_FP_PHASE1_REQUIRED      ((v9x_u16)0x003fu)

#define V9X_I9XX_PTE_VALID               ((v9x_u32)0x00000001ul)
#define V9X_I9XX_PTE_LOCAL               ((v9x_u32)0x00000002ul)
#define V9X_I9XX_PTE_CACHE_MASK          ((v9x_u32)0x00000006ul)
#define V9X_I9XX_PTE_SYSTEM_CACHED       ((v9x_u32)0x00000006ul)
#define V9X_I9XX_PTE_ADDRESS_MASK        ((v9x_u32)0xfffff000ul)
#define V9X_I9XX_PTE_ATTRIBUTE_MASK      ((v9x_u32)0x00000ffful)

#define V9X_I9XX_GTT_COMPLETE            ((v9x_u16)0x0001u)
#define V9X_I9XX_GTT_STABLE              ((v9x_u16)0x0002u)
#define V9X_I9XX_GTT_NONTRIVIAL          ((v9x_u16)0x0004u)
#define V9X_I9XX_GTT_BSM_START           ((v9x_u16)0x0008u)
#define V9X_I9XX_GTT_VBE_BACKED          ((v9x_u16)0x0010u)
#define V9X_I9XX_GTT_RESERVE_BACKED      ((v9x_u16)0x0020u)
#define V9X_I9XX_GTT_PGTBL_MATCH         ((v9x_u16)0x0040u)
#define V9X_I9XX_GTT_PHASE2_REQUIRED     ((v9x_u16)0x007fu)

#define V9X_I9XX_EVENT_MAX               ((v9x_u16)32u)
#define V9X_I9XX_EVENT_DWORDS            ((v9x_u16)20u)
#define V9X_I9XX_EVENT_COMPLETE          ((v9x_u16)0x0001u)
#define V9X_I9XX_EVENT_MMIO_STABLE       ((v9x_u16)0x0002u)
#define V9X_I9XX_EVENT_GTT_STABLE        ((v9x_u16)0x0004u)
#define V9X_I9XX_EVENT_RING_IDLE         ((v9x_u16)0x0008u)
#define V9X_I9XX_EVENT_RING_DISABLED     ((v9x_u16)0x0010u)
#define V9X_I9XX_EVENT_PGTBL_VALID       ((v9x_u16)0x0020u)
#define V9X_I9XX_EVENT_REQUIRED          ((v9x_u16)0x003fu)

/* Fixed dword layout of one Phase 3 event record. */
#define V9X_I9XX_EVENT_SEQUENCE          ((v9x_u16)0u)
#define V9X_I9XX_EVENT_KIND              ((v9x_u16)1u)
#define V9X_I9XX_EVENT_CONTEXT           ((v9x_u16)2u)
#define V9X_I9XX_EVENT_FLAGS             ((v9x_u16)3u)
#define V9X_I9XX_EVENT_PGTBL_CTL         ((v9x_u16)4u)
#define V9X_I9XX_EVENT_RING_TAIL         ((v9x_u16)5u)
#define V9X_I9XX_EVENT_RING_HEAD         ((v9x_u16)6u)
#define V9X_I9XX_EVENT_RING_START        ((v9x_u16)7u)
#define V9X_I9XX_EVENT_RING_CTL          ((v9x_u16)8u)
#define V9X_I9XX_EVENT_HWS_PGA           ((v9x_u16)9u)
#define V9X_I9XX_EVENT_FENCE0            ((v9x_u16)10u)
#define V9X_I9XX_EVENT_GTT_HASH_A        ((v9x_u16)18u)
#define V9X_I9XX_EVENT_GTT_HASH_B        ((v9x_u16)19u)

/* Offsets are documentation-derived and deliberately centralized. */
#define V9X_I9XX_REG_PGTBL_CTL           ((v9x_u32)0x00002020ul)
#define V9X_I9XX_REG_RING_TAIL           ((v9x_u32)0x00002030ul)
#define V9X_I9XX_REG_RING_HEAD           ((v9x_u32)0x00002034ul)
#define V9X_I9XX_REG_RING_START          ((v9x_u32)0x00002038ul)
#define V9X_I9XX_REG_RING_CTL            ((v9x_u32)0x0000203cul)
#define V9X_I9XX_REG_HWS_PGA             ((v9x_u32)0x00002080ul)
#define V9X_I9XX_REG_PIPEA_HTOTAL        ((v9x_u32)0x00060000ul)
#define V9X_I9XX_REG_PIPEA_VTOTAL        ((v9x_u32)0x0006000cul)
#define V9X_I9XX_REG_PIPEA_SRC           ((v9x_u32)0x0006001cul)
#define V9X_I9XX_REG_PIPEA_CONF          ((v9x_u32)0x00070008ul)
#define V9X_I9XX_REG_DSPA_CNTR           ((v9x_u32)0x00070180ul)
#define V9X_I9XX_REG_DSPA_ADDR           ((v9x_u32)0x00070184ul)
#define V9X_I9XX_REG_DSPA_STRIDE         ((v9x_u32)0x00070188ul)
#define V9X_I9XX_REG_PIPEB_HTOTAL        ((v9x_u32)0x00061000ul)
#define V9X_I9XX_REG_PIPEB_VTOTAL        ((v9x_u32)0x0006100cul)
#define V9X_I9XX_REG_PIPEB_SRC           ((v9x_u32)0x0006101cul)
#define V9X_I9XX_REG_PIPEB_CONF          ((v9x_u32)0x00071008ul)
#define V9X_I9XX_REG_DSPB_CNTR           ((v9x_u32)0x00071180ul)
#define V9X_I9XX_REG_DSPB_ADDR           ((v9x_u32)0x00071184ul)
#define V9X_I9XX_REG_DSPB_STRIDE         ((v9x_u32)0x00071188ul)
/*
 * Gen4 (GM965): the plane base is DSPxSURF, 18h past the Gen3 address
 * register, which on Gen4 is DSPxLINOFF - a byte offset added to SURF.
 * Writing SURF is what latches a flip, so LINOFF goes first. A linear
 * surface's SURF must be 128 KiB aligned on the 965 (965 PRM Vol 3
 * 2.10.5.8; i915 i965_plane_min_alignment).
 */
#define V9X_I9XX_GEN4_SURF_FROM_LINOFF   ((v9x_u32)0x00000018ul)
#define V9X_I9XX_GEN4_SURF_ALIGN         ((v9x_u32)0x00020000ul)
/*
 * Read-only instruments, i915 v4.4 i915_reg.h names and offsets.
 *
 * ACTHD (gen2/3 at 0x20c8; gen4+ moved it to 0x2074) is the graphics
 * address of the command the engine is EXECUTING, as against RING_HEAD,
 * which is where the parser is FETCHING. i915's hang check reads it for
 * progress. The two apart at the moment the head reaches the tail is the
 * direct reading of "the parser is done and the engine is not", which two
 * store commands failed to give (intel82, intel83, intel84).
 * INSTDONE (0x2090) is the per-unit done mask; IPEIR/IPEHR hold the
 * instruction that faulted, if one did.
 */
#define V9X_I9XX_REG_ACTHD               ((v9x_u32)0x000020c8ul)
#define V9X_I9XX_REG_INSTDONE            ((v9x_u32)0x00002090ul)
#define V9X_I9XX_REG_IPEIR               ((v9x_u32)0x00002088ul)
#define V9X_I9XX_REG_IPEHR               ((v9x_u32)0x0000208cul)
/* Display layout registers for the in-game capture (review H4). */
#define V9X_I9XX_REG_DSPA_POS            ((v9x_u32)0x0007018cul)
#define V9X_I9XX_REG_DSPA_SIZE           ((v9x_u32)0x00070190ul)
#define V9X_I9XX_REG_DSPB_POS            ((v9x_u32)0x0007118cul)
#define V9X_I9XX_REG_DSPB_SIZE           ((v9x_u32)0x00071190ul)
#define V9X_I9XX_REG_PFIT_CONTROL        ((v9x_u32)0x00061230ul)
#define V9X_I9XX_REG_PFIT_PGM_RATIOS     ((v9x_u32)0x00061234ul)
#define V9X_I9XX_REG_LVDS                ((v9x_u32)0x00061180ul)
#define V9X_I9XX_REG_VGACNTRL            ((v9x_u32)0x00071400ul)
#define V9X_I9XX_SCAN_REG_COUNT          24ul
/*
 * The mode-set state the video BIOS leaves, read-only, for V9XTRACE's
 * clock dump (docs\plans\intel-pineview-gma3150.md, Phase 4 inputs).
 * Offsets from Linux 6.6 i915_reg.h (_DPLL_A/B, _FPA0.._FPB1, DSPFW1-3)
 * and igt intel_reg.h (PP_*, BLC_PWM_CTL, LVDS_PORT_EN).
 */
#define V9X_I9XX_REG_DPLL_A              ((v9x_u32)0x00006014ul)
#define V9X_I9XX_REG_DPLL_B              ((v9x_u32)0x00006018ul)
#define V9X_I9XX_REG_FPA0                ((v9x_u32)0x00006040ul)
#define V9X_I9XX_REG_FPA1                ((v9x_u32)0x00006044ul)
#define V9X_I9XX_REG_FPB0                ((v9x_u32)0x00006048ul)
#define V9X_I9XX_REG_FPB1                ((v9x_u32)0x0000604cul)
#define V9X_I9XX_REG_DSPFW1              ((v9x_u32)0x00070034ul)
#define V9X_I9XX_REG_DSPFW2              ((v9x_u32)0x00070038ul)
#define V9X_I9XX_REG_DSPFW3              ((v9x_u32)0x0007003cul)
#define V9X_I9XX_REG_PP_STATUS           ((v9x_u32)0x00061200ul)
#define V9X_I9XX_REG_PP_CONTROL          ((v9x_u32)0x00061204ul)
#define V9X_I9XX_REG_PP_ON_DELAYS        ((v9x_u32)0x00061208ul)
#define V9X_I9XX_REG_PP_OFF_DELAYS       ((v9x_u32)0x0006120cul)
#define V9X_I9XX_REG_PP_DIVISOR          ((v9x_u32)0x00061210ul)
#define V9X_I9XX_REG_BLC_PWM_CTL         ((v9x_u32)0x00061254ul)
#define V9X_I9XX_LVDS_PORT_EN            ((v9x_u32)0x80000000ul)
/*
 * The scanout's position, read-only, per pipe.
 *
 * DSL is the current display line in bits 11:0 (Linux i915_reg.h: _PIPEADSL
 * 0x70000, DSL_LINEMASK_GEN3 0x00000fff). The frame counter on Gen3 is split
 * across two registers: the high 16 bits in FRAMEHIGH (_PIPEAFRAMEHIGH
 * 0x70040, PIPE_FRAME_HIGH_MASK 0x0000ffff) and the low 8 bits in the top
 * byte of FRAMEPIXEL (_PIPEAFRAMEPIXEL 0x70044, PIPE_FRAME_LOW_MASK
 * 0xff000000), whose low 24 bits are the pixel count within the frame.
 * Pipe B is the same layout at +0x1000.
 *
 * Read so that a flip path has a vblank source it has SEEN move rather than
 * one assumed from the VGA status port. Added 2026-09-17; UNMEASURED on the
 * 945GSE until a capture shows the line counter sweep and the frame counter
 * advance.
 */
#define V9X_I9XX_REG_PIPEA_DSL           ((v9x_u32)0x00070000ul)
#define V9X_I9XX_REG_PIPEA_FRAMEHIGH     ((v9x_u32)0x00070040ul)
#define V9X_I9XX_REG_PIPEA_FRAMEPIXEL    ((v9x_u32)0x00070044ul)
#define V9X_I9XX_REG_PIPEB_DSL           ((v9x_u32)0x00071000ul)
#define V9X_I9XX_REG_PIPEB_FRAMEHIGH     ((v9x_u32)0x00071040ul)
#define V9X_I9XX_REG_PIPEB_FRAMEPIXEL    ((v9x_u32)0x00071044ul)
#define V9X_I9XX_DSL_LINE_MASK           ((v9x_u32)0x00000ffful)
#define V9X_I9XX_FRAME_HIGH_MASK         ((v9x_u32)0x0000fffful)
#define V9X_I9XX_FRAME_LOW_SHIFT         24
/* The composed counter is 24 bits: high 16 above low 8. */
#define V9X_I9XX_FRAME_COUNT_MASK        ((v9x_u32)0x00fffffful)

/*
 * A run of scanline readings, summarised as it is fed.
 *
 * The HAL reads the registers - it is the only side with the window mapped
 * at draw time - and this is what it does with the values, kept in pure C so
 * a host test can say what a sweeping counter and a stuck one each look
 * like. `changes` counts readings that differed from the previous one; a
 * live pipe gives many, a dead register gives none, and a register that
 * reads back a constant other than zero gives none either - which is why the
 * count and not the value is the evidence.
 */
struct v9x_i9xx_scan_summary {
    v9x_u32 samples;
    v9x_u32 line_min;
    v9x_u32 line_max;
    v9x_u32 line_changes;
    v9x_u32 line_last;
    v9x_u32 frame_first;
    v9x_u32 frame_last;
    /*
     * The line the counter read on the FIRST sample whose frame count had
     * changed from the previous sample, and whether one was seen. This is
     * where the frame counter ticks, in the display-line register's own
     * units - which is the one number that says whether DSL >= vactive is
     * the blank, and intel65/66 say the flip path does not know.
     */
    v9x_u32 tick_line;
    v9x_u32 tick_seen;
};

/* src\chipsets\intel\i9xx_flip.c */
v9x_u32 v9x_i9xx_flip_stream_extent(void);
v9x_status v9x_i9xx_build_flip_stream(
    v9x_u32 plane, v9x_u32 pitch, v9x_u32 base, v9x_u32 vram_bytes,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);
/* V9X_TRUE when the stream is exactly the flip for these arguments;
 * otherwise V9X_FALSE with the first offending dword's index. */
v9x_u16 v9x_i9xx_decode_flip_stream(
    const v9x_u32 *stream, v9x_u32 dword_count,
    v9x_u32 plane, v9x_u32 pitch, v9x_u32 base, v9x_u32 vram_bytes,
    v9x_u32 *rejected_index);
v9x_u32 v9x_i9xx_flip_pending_bit(v9x_u32 plane);
/*
 * The breadcrumb as a FILL: one XY_COLOR_BLT of a single 32-bit pixel, the
 * pixel's colour being the sequence number, into a dword of the status page
 * at graphics address `destination`. Eight dwords, the Phase 4 packet
 * exactly: the blit, the MI_FLUSH behind it, and the MI_NOOP pad.
 *
 * Why a fill and not a store: three MI stores by two mechanisms (IMM to a
 * GTT address, INDEX into an HWS_PGA page) were consumed by the parser and
 * never seen by the CPU (intel82, 83, 84). The XY_COLOR_BLT is the one GPU
 * write this machine has MEASURED reaching memory the CPU reads back through
 * the aperture: Phase 4 S09/S10, 2026-09-14, ScratchGuard=PASS. It is
 * pipelined behind the MI_FLUSH ahead of it like any other command, so the
 * colour arriving says the drawing before the flush is finished.
 *
 * Why the trailing MI_FLUSH is part of the packet and not the caller's
 * business: what Phase 4 measured reaching the CPU was blit-flush-pad
 * (intel_ring16.c, S09, eight dwords), and the flush is what writes the
 * blit out of the render cache to the memory the CPU reads back. The
 * flush the runtime puts AHEAD of the breadcrumb cannot flush a write
 * that follows it, and the self-test submits the packet with nothing
 * ahead of it at all. Without the suffix a buffered breadcrumb can fail
 * the self-test and disable the channel for a reason that is not the
 * mapping's (review of 43c00be).
 */
#define V9X_I9XX_BREADCRUMB_STREAM_DWORDS 8ul
#define V9X_I9XX_BREADCRUMB_PITCH         64u
v9x_status v9x_i9xx_build_breadcrumb_stream(
    v9x_u32 destination, v9x_u32 value,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);

/*
 * DirectDraw blits through the ring (src\chipsets\intel\i9xx_blt.c).
 * docs\plans\intel-gen3-directdraw-blits.md.
 *
 * gt/intel_gpu_commands.h, as transcribed in section 5 of
 * docs\decisions\2026-08-17-intel-gma-gen3-hardware-audit.md:
 *
 *   XY_COLOR_BLT    = 2 << 29 | 0x50 << 22, length 4: cmd, BR13, (y1 << 16 |
 *                     x1), (y2 << 16 | x2), destination address, colour
 *   XY_SRC_COPY_BLT = 2 << 29 | 0x53 << 22, length 6: the same five, then
 *                     (src y1 << 16 | src x1), source pitch, source address
 *   BR13            = colour depth (bits 25:24) | ROP (bits 23:16) | pitch
 *
 * Neither 2D header carries the write-enable bits 21:20 that
 * V9X_I9XX_XY_COLOR_BLT has: they select the alpha and RGB channels of a
 * 32-bpp destination, and xf86-video-intel's i830_accel.c sets them only
 * when bitsPerPixel is 32. At 32 bpp the builder adds both
 * (V9X_I9XX_BLT_WRITE_ARGB), the form the Phase 4 breadcrumb has run on the
 * netbook since 2026-09-14; at 8 and 16 bpp the decoder refuses them
 * (docs\plans\32bpp-acceleration-and-3d.md, Phase 1).
 *
 * The 16-bit depth code is RGB565 for every 16-bit surface, including a
 * 1555 texture or a depth buffer: PATCOPY and SRCCOPY do no per-channel
 * arithmetic, so at this depth the field says how wide a pixel is and
 * nothing else. That is the audit's reading of the encodings and it is
 * unmeasured on this part.
 */
#define V9X_I9XX_XY_COLOR_BLT_2D         ((v9x_u32)0x54000004ul)
#define V9X_I9XX_XY_SRC_COPY_BLT         ((v9x_u32)0x54c00006ul)
#define V9X_I9XX_BLT_ROP_SRCCOPY         ((v9x_u32)0x00cc0000ul)
#define V9X_I9XX_BLT_DEPTH_8             ((v9x_u32)0x00000000ul)
#define V9X_I9XX_BLT_DEPTH_565           ((v9x_u32)0x01000000ul)
#define V9X_I9XX_BLT_WRITE_ARGB          ((v9x_u32)0x00300000ul)
/*
 * The two halves of that pair (Mesa 20.3.5 intel_reg.h XY_BLT_WRITE_ALPHA
 * 1 << 21, XY_BLT_WRITE_RGB 1 << 20). Mesa's classic i915 intel_blit.c
 * clears a D24S8 buffer with them: depth by RGB alone, stencil by alpha
 * alone, the stencil value at bits 31:24. Unmeasured on this part.
 */
#define V9X_I9XX_BLT_WRITE_ALPHA         ((v9x_u32)0x00200000ul)
#define V9X_I9XX_BLT_WRITE_RGB           ((v9x_u32)0x00100000ul)
#define V9X_I9XX_BLT_COLOR_DWORDS        6ul
#define V9X_I9XX_BLT_COPY_DWORDS         8ul
/* BR13's pitch and each coordinate are 16-bit fields; the audit bounds the
 * pitch below 32 KiB, and the coordinates are held to the same bound so
 * that neither can be read as negative. */
#define V9X_I9XX_BLT_FIELD_LIMIT         32768ul
/* The longest sealed stream: copy, MI_FLUSH, breadcrumb, pad. */
#define V9X_I9XX_BLT_STREAM_DWORDS       (V9X_I9XX_BLT_COPY_DWORDS + 1ul + \
                                          V9X_I9XX_BREADCRUMB_STREAM_DWORDS + \
                                          1ul)

/*
 * One blit's operands, in the terms the DirectDraw core already has: each
 * surface's base as a framebuffer byte offset (which is its graphics
 * address on this part - the flip relies on the same identity) and its
 * pitch, and the rectangle surface-relative, right and bottom exclusive.
 * The source fields are ignored by a fill and the colour by a copy.
 */
struct v9x_i9xx_blt {
    v9x_u32 bytes_per_pixel;
    v9x_u32 vram_bytes;
    v9x_u32 destination_base;
    v9x_u32 destination_pitch;
    v9x_u32 left;
    v9x_u32 top;
    v9x_u32 right;
    v9x_u32 bottom;
    v9x_u32 source_base;
    v9x_u32 source_pitch;
    v9x_u32 source_left;
    v9x_u32 source_top;
    v9x_u32 color;
};

/*
 * The blit and the MI_FLUSH behind it: 7 dwords for a fill, 9 for a copy.
 * The caller seals the stream with a breadcrumb and pads it even.
 * INVALID_ARGUMENT for an operand the packet cannot carry,
 * INSUFFICIENT_MEMORY for a rectangle reaching past vram_bytes, and
 * UNSUPPORTED for a copy whose source and destination overlap.
 */
v9x_status v9x_i9xx_build_fill_blt(const struct v9x_i9xx_blt *blt,
                                   v9x_u32 *stream, v9x_u32 capacity,
                                   v9x_u32 *written);
v9x_status v9x_i9xx_build_copy_blt(const struct v9x_i9xx_blt *blt,
                                   v9x_u32 *stream, v9x_u32 capacity,
                                   v9x_u32 *written);
/*
 * A 32-bpp fill writing only `channels`: V9X_I9XX_BLT_WRITE_RGB (a D24S8
 * cell's depth), V9X_I9XX_BLT_WRITE_ALPHA (its stencil) or both, the last
 * the plain fill exactly. INVALID_ARGUMENT for any other channel set or
 * another depth. Flat builds only (docs\plans\stencil-buffers.md, step 3):
 * i9xx_blt.c is linked into the 16-bit driver's LEAFCODE too, which has
 * no stencil to clear and no bytes to spare. Open Watcom defines _M_IX86
 * for 16-bit targets, so for it only __386__ says flat.
 */
#if defined(__WATCOMC__)
#if defined(__386__)
#define V9X_I9XX_BLT_MASKED 1
#else
#define V9X_I9XX_BLT_MASKED 0
#endif
#else
#define V9X_I9XX_BLT_MASKED 1
#endif
#if V9X_I9XX_BLT_MASKED
v9x_status v9x_i9xx_build_masked_fill_blt(const struct v9x_i9xx_blt *blt,
                                          v9x_u32 channels,
                                          v9x_u32 *stream, v9x_u32 capacity,
                                          v9x_u32 *written);
#endif
/*
 * The 2D allowlist, applied to the sealed stream and trusting nothing the
 * builders did: 8- or 16-bpp fills and copies wholly inside vram_bytes,
 * each followed by MI_FLUSH (a 32-bpp fill also with RGB or alpha alone,
 * in flat builds); MI_FLUSH and MI_NOOP; and, when
 * breadcrumb_offset is non-zero, exactly one breadcrumb packet there,
 * directly behind an MI_FLUSH and followed by nothing but MI_NOOP. When
 * breadcrumb_offset is zero no breadcrumb is accepted. V9X_TRUE, or
 * V9X_FALSE with the first offending dword's index.
 */
v9x_u16 v9x_i9xx_decode_blt_stream(const v9x_u32 *stream,
                                   v9x_u32 dword_count,
                                   v9x_u32 bytes_per_pixel,
                                   v9x_u32 vram_bytes,
                                   v9x_u32 breadcrumb_offset,
                                   v9x_u32 *rejected_index);

/* src\chipsets\intel\i9xx_scanline.c */
void v9x_i9xx_scan_begin(struct v9x_i9xx_scan_summary *summary);
void v9x_i9xx_scan_feed(struct v9x_i9xx_scan_summary *summary,
                        v9x_u32 dsl_raw, v9x_u32 frame_high_raw,
                        v9x_u32 frame_pixel_raw);
/* Frames elapsed between the first and last feed, modulo the 24-bit
 * counter. Zero with no samples. */
v9x_u32 v9x_i9xx_scan_frames(const struct v9x_i9xx_scan_summary *summary);
/* The 24-bit frame counter composed from its two registers; the flip path
 * reads it at issue and again to know a retrace has passed. */
v9x_u32 v9x_i9xx_frame_count(v9x_u32 frame_high_raw, v9x_u32 frame_pixel_raw);

struct v9x_i9xx_pipe_snapshot {
    v9x_u32 pipe_conf;
    v9x_u32 htotal;
    v9x_u32 vtotal;
    v9x_u32 pipe_src;
    v9x_u32 plane_control;
    v9x_u32 plane_address;
    v9x_u32 plane_stride;
};

struct v9x_i9xx_mmio_snapshot {
    v9x_u32 pgtbl_ctl;
    v9x_u32 ring_tail;
    v9x_u32 ring_head;
    v9x_u32 ring_start;
    v9x_u32 ring_ctl;
    v9x_u32 hws_pga;
    struct v9x_i9xx_pipe_snapshot pipe[V9X_I9XX_PIPE_COUNT];
};

struct v9x_i9xx_mode_expectation {
    v9x_u16 width;
    v9x_u16 height;
    v9x_u16 bits_per_pixel;
    v9x_u16 pitch_bytes;
    v9x_u32 gmadr_aperture_bytes;
};

struct v9x_i9xx_fingerprint {
    v9x_u16 flags;
    v9x_u16 live_pipe;
    v9x_u16 live_plane;
    v9x_u16 timing_width;
    v9x_u16 timing_height;
    v9x_u16 total_width;
    v9x_u16 total_height;
    v9x_u16 source_width;
    v9x_u16 source_height;
    v9x_u16 plane_bits_per_pixel;
    v9x_u16 plane_stride;
    v9x_u32 plane_address;
};

struct v9x_i9xx_pte {
    v9x_u32 raw;
    v9x_u32 physical_page;
    v9x_u16 present;
    v9x_u16 cache_bits;
    v9x_u16 known_attributes;
};

/* The first-write sandbox borrows the top 128 KiB already proved to be a
 * linear BSM mapping in Phase 2.  DirectDraw may publish only heap_bytes. */
struct v9x_i9xx_sandbox_layout {
    v9x_u32 heap_bytes;
    v9x_u32 reserve_offset;
    v9x_u32 reserve_physical;
    v9x_u32 ring_offset;
    v9x_u32 ring_physical;
    v9x_u32 ring_bytes;
    v9x_u32 hws_offset;
    v9x_u32 hws_physical;
    v9x_u32 scratch_offset;
    v9x_u32 scratch_physical;
    v9x_u32 scratch_bytes;
    /*
     * Appended at Phase 5. Every member here must be v9x_u32: the whole struct
     * is zeroed by walking it as a v9x_u32 array, so a member of any other
     * width would leave part of itself uninitialised. There is no positional
     * initialiser of this struct anywhere, which is what makes appending safe.
     *
     * The scratch page doubles as the target's lower guard, so it has no
     * separate member; the upper guard sits immediately above the target.
     */
    v9x_u32 target_offset;
    v9x_u32 target_physical;
    v9x_u32 target_bytes;
    v9x_u32 target_pitch;
    v9x_u32 guard_upper_offset;
    v9x_u32 guard_upper_physical;
    /*
     * Appended at Phase 6, on the same append-only terms: every member is a
     * v9x_u32 because the struct is zeroed by walking it as a v9x_u32 array.
     *
     * The texture sits ABOVE the upper guard, so that guard is its lower one,
     * and it has a guard page of its own above. Same arrangement as the render
     * target, for the same reason: a write that leaves the texture is caught
     * on whichever side it leaves from.
     */
    v9x_u32 texture_offset;
    v9x_u32 texture_physical;
    v9x_u32 texture_bytes;
    v9x_u32 texture_pitch;
    v9x_u32 texture_guard_offset;
    v9x_u32 texture_guard_physical;
    /*
     * The depth buffer and its upper guard. The texture's guard page serves as
     * its lower one, on the same pattern the target and texture already use.
     */
    v9x_u32 depth_offset;
    v9x_u32 depth_physical;
    v9x_u32 depth_bytes;
    v9x_u32 depth_pitch;
    v9x_u32 depth_guard_offset;
    v9x_u32 depth_guard_physical;
};

/* A command is never split across the physical end of the ring.  pad_dwords
 * are MI_NOOPs to the end; command_tail is then zero. */
struct v9x_i9xx_ring_plan {
    v9x_u32 command_tail;
    v9x_u32 next_tail;
    v9x_u32 pad_dwords;
    v9x_u32 command_dwords;
    v9x_u32 consumed_bytes;
};

struct v9x_i9xx_arm_request {
    const char *token;
    const char *in_flight;
    v9x_u32 configured_crc;
    v9x_u32 packet_crc;
    v9x_u16 enable_this_boot;
    v9x_u16 safe_mode;
    v9x_u16 errata_gate;
    v9x_u16 vendor_id;
    v9x_u16 device_id;
    v9x_u16 revision;
    v9x_u16 phase;
    /*
     * What the CALLER is arming, as distinct from what the token claims.
     * v9x_i9xx_arm_evaluate used to hardcode Phase 4 on both sides, so a
     * Phase 5 caller could not express the question at all. The two must
     * match, which is what stops a Phase 4 token reaching Phase 5.
     */
    v9x_u16 expected_phase;
};

/*
 * One sequence machine, parameterised by a step range, so Phase 4 and
 * Phase 5 can use disjoint step numbers and a log line is never
 * ambiguous about which phase produced it. Phase 5 numbers from 20.
 *
 * The struct keeps its name and the Phase 4 entry points stay as thin
 * wrappers, so intel_exec16.c and its twelve existing tests are untouched.
 */
struct v9x_i9xx_phase4_sequence {
    v9x_u16 completed_step;
    v9x_u16 poisoned;
    v9x_u16 first_step;
    v9x_u16 last_step;
};

/* Phase 5 sequencer steps, numbered from 20 so a hang is attributable to
 * a phase from the step number alone. */
#define V9X_I9XX_P5_STEP_FIRST           ((v9x_u16)20u)
#define V9X_I9XX_P5_STEP_LAST            ((v9x_u16)29u)

/* Streaming so the 16-bit diagnostic never needs a 256-KiB near array. */
struct v9x_i9xx_gtt_inventory {
    v9x_u16 flags;
    v9x_u16 reserve_ok;
    v9x_u32 expected_entries;
    v9x_u32 next_entry;
    v9x_u32 bsm;
    v9x_u32 stolen_bytes;
    v9x_u32 pgtbl_ctl;
    v9x_u32 gtt_storage_physical;
    v9x_u32 vbe_pages;
    v9x_u32 hash_stream;
    v9x_u32 hash_first;
    v9x_u32 hash_second;
    v9x_u32 present_entries;
    v9x_u32 uncached_entries;
    v9x_u32 local_entries;
    v9x_u32 cached_entries;
    v9x_u32 unknown_attribute_entries;
    v9x_u32 run_count;
    v9x_u32 backed_prefix_entries;
    v9x_u32 reserve_first_entry;
    v9x_u32 reserve_entry_count;
    v9x_u32 reserve_aperture_offset;
    v9x_u32 reserve_physical;
    v9x_u32 first_raw;
    v9x_u32 previous_raw;
    v9x_u32 previous_physical;
    v9x_u32 previous_stride;
    v9x_u32 run_length;
    v9x_u16 previous_present;
    v9x_u16 previous_attributes;
    v9x_u16 prefix_open;
    v9x_u16 all_zero;
    v9x_u16 all_ones;
};

v9x_status v9x_i9xx_analyze_fingerprint(
    const struct v9x_i9xx_mmio_snapshot *first,
    const struct v9x_i9xx_mmio_snapshot *second,
    const struct v9x_i9xx_mode_expectation *expected,
    struct v9x_i9xx_fingerprint *result);
v9x_status v9x_i9xx_decode_pte(v9x_u32 raw, struct v9x_i9xx_pte *pte);
v9x_status v9x_i9xx_gtt_inventory_begin(
    struct v9x_i9xx_gtt_inventory *inventory,
    v9x_u32 entry_count, v9x_u32 bsm, v9x_u32 stolen_bytes,
    v9x_u32 vbe_bytes, v9x_u32 pgtbl_ctl);
v9x_status v9x_i9xx_gtt_inventory_add(
    struct v9x_i9xx_gtt_inventory *inventory,
    v9x_u32 entry, v9x_u32 raw);
v9x_status v9x_i9xx_gtt_inventory_finish(
    struct v9x_i9xx_gtt_inventory *inventory,
    v9x_u32 hash_first, v9x_u32 hash_second);
/*
 * The only i9xx_* entry point called from outside the I9XXCODE segment:
 * gma950_hw16.c owns the near V9X_HW16_DEVICE table and so stays in _TEXT.
 * See velocity9x/intel16.h for why the qualifier is here.
 */
v9x_status V9X_I9XX_FAR v9x_i9xx_sandbox_calculate(
    v9x_u32 vbe_bytes, v9x_u32 bsm,
    struct v9x_i9xx_sandbox_layout *layout);
/*
 * The address field of RING_HEAD. The upper bits are a WRAP COUNT.
 *
 * This lived as a bare `and eax, 001ffffch` in loader.asm and nowhere else -
 * one number, in assembly, with nothing to compare it against. A second
 * submission path needs the same mask, and a second copy of a constant is how
 * this project's recurring defect starts. check-tree ties the two together.
 */
#define V9X_I9XX_RING_HEAD_MASK          ((v9x_u32)0x001ffffcul)

/*
 * Has the submission that ended at `tail_after` completed?
 *
 * The wrap count must be masked off before the comparison; comparing the raw
 * register would never match. Host-testable, and the predicate rather than the
 * mask is what a caller should use - a caller holding the mask is a caller
 * that can forget to apply it.
 */
v9x_u16 v9x_i9xx_ring_submission_complete(
    v9x_u32 head_register, v9x_u32 tail_after);

/* Breadcrumb sequence arithmetic. Zero is reserved for "nothing owed".
 * reached uses serial-number order, so observing a later store also completes
 * an earlier process's wait, including across the 0xffffffff -> 1 wrap. */
v9x_u32 v9x_i9xx_sequence_next(v9x_u32 current);
v9x_u16 v9x_i9xx_sequence_reached(v9x_u32 observed, v9x_u32 expected);

v9x_status v9x_i9xx_ring_free_space(
    v9x_u32 head, v9x_u32 tail, v9x_u32 ring_bytes,
    v9x_u32 *free_bytes);
/* Far: the 16-bit driver's GDI copies (gdi_gen3.c, in LEAFCODE) plan their
 * submission with it, and it lives in I9XXCODE. */
v9x_status V9X_I9XX_FAR v9x_i9xx_ring_plan(
    v9x_u32 head, v9x_u32 tail, v9x_u32 ring_bytes,
    v9x_u32 command_dwords, struct v9x_i9xx_ring_plan *plan);
v9x_status v9x_i9xx_build_mi_probe(v9x_u32 *stream, v9x_u32 capacity,
                                    v9x_u32 *written);
v9x_status v9x_i9xx_build_color_blt(
    v9x_u32 destination, v9x_u16 width, v9x_u16 height,
    v9x_u16 pitch, v9x_u32 color,
    v9x_u32 scratch_offset, v9x_u32 scratch_bytes,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);
v9x_status v9x_i9xx_decode_phase4_stream(
    const v9x_u32 *stream, v9x_u32 dword_count,
    v9x_u32 scratch_offset, v9x_u32 scratch_bytes);
v9x_u32 v9x_i9xx_crc32_dwords(const v9x_u32 *stream,
                               v9x_u32 dword_count);
/* CRC of probe, full-ring NOOP wrap, repeated probe and BLT; no large buffer. */
v9x_u32 v9x_i9xx_phase4_execution_crc(const v9x_u32 *probe,
                                        const v9x_u32 *blt);
v9x_u16 v9x_i9xx_token_valid(const char *text);
v9x_u16 v9x_i9xx_parse_crc_hex(const char *text, v9x_u32 *value);
v9x_status v9x_i9xx_arm_evaluate(
    const struct v9x_i9xx_arm_request *request, v9x_u16 *rejection);
void v9x_i9xx_phase4_sequence_begin(struct v9x_i9xx_phase4_sequence *state);
void v9x_i9xx_sequence_begin_range(
    struct v9x_i9xx_phase4_sequence *state,
    v9x_u16 first_step, v9x_u16 last_step);
void v9x_i9xx_phase5_sequence_begin(
    struct v9x_i9xx_phase4_sequence *state);

/*
 * The two-phase arm transaction.
 *
 * Phase 5 cannot simply reuse the Phase 4 arm path. That path compares
 * the on-disk CRC with the Phase 4 execution CRC and, on success,
 * records the final result and clears IntelInFlight. A Phase 5 token
 * carrying a Phase 5 CRC can therefore neither pass that preflight nor
 * retain its authority until the draw.
 *
 * So a chained run is one transaction over two executions: the Phase 4
 * replay must still pass its own generated stream and CRC gate, but the
 * token is not completed and IntelInFlight is not cleared until the
 * Phase 5 result is known. A power cut between the phases therefore
 * leaves the token in flight, which is what makes the one-shot property
 * survive the chain.
 */
#define V9X_I9XX_CHAIN_OK               ((v9x_u16)0u)
#define V9X_I9XX_CHAIN_REJECT_PHASE     ((v9x_u16)1u)
#define V9X_I9XX_CHAIN_REJECT_ARM       ((v9x_u16)2u)
#define V9X_I9XX_CHAIN_REJECT_COMBINED  ((v9x_u16)3u)
#define V9X_I9XX_CHAIN_REJECT_REPLAY    ((v9x_u16)4u)
#define V9X_I9XX_CHAIN_REJECT_P4_CRC    ((v9x_u16)5u)
#define V9X_I9XX_CHAIN_REJECT_P5_CRC    ((v9x_u16)6u)

/* Where a chained run has got to. Completion is the ONLY state in which
 * the token may be retired and IntelInFlight cleared. */
#define V9X_I9XX_CHAIN_STATE_IDLE       ((v9x_u16)0u)
#define V9X_I9XX_CHAIN_STATE_ARMED      ((v9x_u16)1u)
#define V9X_I9XX_CHAIN_STATE_REPLAYED   ((v9x_u16)2u)
#define V9X_I9XX_CHAIN_STATE_DREW       ((v9x_u16)3u)
#define V9X_I9XX_CHAIN_STATE_FAILED     ((v9x_u16)4u)

struct v9x_i9xx_chain {
    v9x_u16 state;
    v9x_u16 token_retired;
    v9x_u16 in_flight_cleared;
};

/*
 * Which arm gate a consumed token must pass, decided from what the token
 * claims and what the running build actually contains.
 *
 * This is policy, so it lives here in host-testable C rather than inside the
 * Win16 executor that acts on it. The defect it exists to prevent was real:
 * the driver never read IntelArmPhase at all, so the Phase 4 boot latch was
 * the only thing gating Phase 5, and "is this token allowed to draw?" was a
 * question nothing asked.
 */
#define V9X_I9XX_GATE_NONE        ((v9x_u16)0u)
#define V9X_I9XX_GATE_STANDALONE  ((v9x_u16)1u)
#define V9X_I9XX_GATE_CHAINED     ((v9x_u16)2u)
#define V9X_I9XX_GATE_REFUSE      ((v9x_u16)3u)

v9x_u16 v9x_i9xx_arm_gate_for(v9x_u16 armed, v9x_u16 arm_phase,
                               v9x_u16 phase5_built);

v9x_u16 v9x_i9xx_chain_begin(
    struct v9x_i9xx_chain *chain,
    const struct v9x_i9xx_arm_request *request,
    v9x_u32 combined_crc, v9x_u32 phase4_crc, v9x_u32 phase5_crc);
v9x_u16 v9x_i9xx_chain_replay_done(
    struct v9x_i9xx_chain *chain, v9x_u16 replay_passed,
    v9x_u32 observed_phase4_crc, v9x_u32 expected_phase4_crc);
v9x_u16 v9x_i9xx_chain_draw_done(
    struct v9x_i9xx_chain *chain, v9x_u16 draw_passed,
    v9x_u32 observed_phase5_crc, v9x_u32 expected_phase5_crc);
v9x_u32 v9x_i9xx_combined_arm_crc(v9x_u32 phase4_crc,
                                   v9x_u32 phase5_crc);
v9x_status v9x_i9xx_phase4_sequence_commit(
    struct v9x_i9xx_phase4_sequence *state, v9x_u16 step);
void v9x_i9xx_phase4_sequence_poison(
    struct v9x_i9xx_phase4_sequence *state);

v9x_status v9x_intel_gma_probe(struct v9x_backend_state *state,
                               const struct v9x_pci_identity *pci);
v9x_status v9x_intel_gma_bind_framebuffer(
    struct v9x_backend_state *state,
    const struct v9x_pci_bar_resource *bar,
    v9x_u32 detected_vram_bytes,
    v9x_u32 override_vram_bytes);
v9x_status v9x_intel_gma_validate_mode(
    struct v9x_backend_state *state,
    const struct v9x_mode_request *request,
    struct v9x_mode_layout *layout);
const struct v9x_backend_ops *v9x_intel_gma_backend(void);

#endif
