/*
 * Engine identity and capability values.
 *
 * These are the one vocabulary shared by all three execution contexts: the
 * 16-bit chip modules that fill the engine descriptor, the 16-bit driver that
 * clamps its DirectDraw caps from it, and the flat 32-bit HAL that selects its
 * engine ops from it. They are therefore in a header of their own, with no
 * includes and no dependency on <windows.h>, so that
 * include\velocity9x\hw16.h can stay free of the OS boundary and
 * include\velocity9x\win9x_ddraw_abi.h no longer has to reach into the
 * 16-bit hardware layer to find them.
 *
 * engine_type names the chip's drawing engine and selects a code path.
 * engine_caps says what that engine will do and is a mask, so a chip can
 * carry an engine with only part of the family's capability set.
 */
#ifndef VELOCITY9X_ENGINE_ABI_H
#define VELOCITY9X_ENGINE_ABI_H

#define V9X_DD_ENGINE_TYPE_NONE         0ul
#define V9X_DD_ENGINE_TYPE_S3_VIRGE_DX  1ul
#define V9X_DD_ENGINE_TYPE_S3_TRIO64    2ul
/*
 * Intel Gen3, meaning the GMA 950 on the 945GSE and nothing wider.
 *
 * 3 is the next free value. Assigning it does NOT publish anything: the
 * intel-gma family manifest still declares EngineType NONE, and the engine
 * behind this value reports itself not ready. What the value buys is that the
 * selector arms exist and are tested, so what remains is the engine body
 * rather than the plumbing around it.
 */
#define V9X_DD_ENGINE_TYPE_INTEL_GEN3   3ul
/* ATI Mach64 VTB+ engine. Declared for Phase 1 plumbing; ATI manifests remain
 * NONE until the physical 2D/3D gates publish a measured capability set. */
#define V9X_DD_ENGINE_TYPE_ATI_MACH64   4ul
/*
 * ATI Rage II class (264GT2C, the Rage IIC): the Mach64 register window and
 * 2D engine, but no triangle setup engine. A type of its own because the
 * selectors route by type, and ATI_MACH64 reaches d3d_mach64.c, whose every
 * triangle is a setup-engine packet this chip cannot take
 * (docs\decisions\2026-10-02-rage-iic-register-survey.md).
 */
#define V9X_DD_ENGINE_TYPE_ATI_RAGE2    5ul
/*
 * SiS 6326 2D engine, MMIO through BAR1: solid fill and screen copy, built by
 * src\chipsets\sis\sis6326_engine.c and measured byte-exact on the card at 8
 * and 16 bpp (docs\decisions\2026-10-05-sis6326-2d-engine-writes.md); and
 * the 3D engine, src\display32\d3d\d3d_sis6326.c, which d3d_select.c gives
 * this type (docs\decisions\2026-10-05-sis6326-3d-*.md).
 */
#define V9X_DD_ENGINE_TYPE_SIS_6326     6ul
/*
 * Matrox Millennium drawing engine (MGA-2064W and MGA-2164W), MMIO through
 * the 16 KiB control aperture: solid fill and screen copy, built by
 * src\chipsets\matrox\mga_engine.c. The 2164W adds a texture engine
 * (d3d_mga.c) and its hook stamps V9X_DD_ENGINE_CAP_D3D; the 2064W has none,
 * so d3d_select.c gives this type an engine only with that cap, and software
 * Direct3D still wins when it is selected.
 */
#define V9X_DD_ENGINE_TYPE_MGA          7ul
/*
 * 3dfx VSA-100 2D engine (Voodoo4, Voodoo5), MMIO through BAR0's 2D block:
 * solid fill and screen copy, built by src\chipsets\tdfx\tdfx_2d.c and
 * measured pixel-exact on the Voodoo4 4500
 * (docs\decisions\2026-10-11-voodoo4-2d-engine-fills-and-copies-pixel-exact.md).
 * No Direct3D engine yet, so d3d_select.c gives this type none.
 */
#define V9X_DD_ENGINE_TYPE_TDFX         8ul
/*
 * Intel Gen7.5 (Haswell) blitter: solid fill and screen copy on the BCS ring
 * (engines\eng_hsw.c), commands from src\chipsets\intel\hsw_3d.c. The ring,
 * its placement and the forcewake it runs under were measured in
 * docs\decisions\2026-10-17-haswell-phase-b1-bcs-ring.md. No Direct3D
 * engine, so d3d_select.c gives this type none.
 */
#define V9X_DD_ENGINE_TYPE_INTEL_GEN75  9ul
/*
 * ATI Rage 128 2D engine, direct register writes through the 16 KiB register
 * BAR with the CCE in NONPM4 (engines\eng_r128.c): solid fill and screen
 * copy, built by src\chipsets\ati\rage128\r128_2d.c and measured byte-exact
 * at 8, 16 and 32 bpp on a Rage Fury Pro
 * (docs\decisions\2026-10-22-rage128-2d-write-probe.md). Not a Mach64: never
 * ATI_MACH64. No Direct3D engine, so d3d_select.c gives this type none.
 */
#define V9X_DD_ENGINE_TYPE_ATI_RAGE128  10ul
/*
 * AMD Evergreen async DMA engine (engines\eng_eg.c): solid fill and screen
 * copy as linear VRAM runs, one packet a row, through a ring in VRAM behind
 * the 128 KiB register BAR. Evergreen has no fixed-function 2D engine; the
 * packets are built by src\chipsets\ati\evergreen\eg_dma.c and ran
 * byte-exact on an HD 5450 (docs\decisions\2026-10-26-cedar-dma-write-
 * probe.md). No Direct3D engine, so d3d_select.c gives this type none.
 */
#define V9X_DD_ENGINE_TYPE_ATI_EVERGREEN 11ul
/*
 * AMD Carrizo SDMA engine (engines\eng_vi.c): solid fill and screen copy
 * as Evergreen's DMA plans written as SDMA packets
 * (src\chipsets\ati\vi\vi_sdma.c), through a ring in the carve-out behind
 * the 256 KiB register BAR, with AMD's microcode loaded into the engine
 * directly. The packets ran byte-exact on a Radeon R7E
 * (docs\decisions\2026-10-28-carrizo-sdma-write-probe.md). No Direct3D
 * engine, so d3d_select.c gives this type none.
 */
#define V9X_DD_ENGINE_TYPE_ATI_VI       12ul
/*
 * NVIDIA RIVA 128 (NV3) 2D engine (engines\eng_nv3.c): solid fill and
 * screen copy through PFIFO channel 0's objects, written by the CPU into
 * BAR0's USER area, after Linux rivafb's bring-up of PFIFO, PGRAPH and
 * RAMIN (src\chipsets\nvidia\nv3_2d.c). Measured right on the RIVA 128ZX
 * (docs\decisions\2026-11-02-riva128-2d-engine-writes.md). No Direct3D
 * engine, so d3d_select.c gives this type none.
 */
#define V9X_DD_ENGINE_TYPE_NV3          13ul
/*
 * ATI Radeon X1200 IGP (RS690) 2D engine, direct register writes through
 * the 64 KiB register BAR with the CP's queues off (engines\eng_rs690.c):
 * solid fill and screen copy, built by src\chipsets\ati\rs690\rs690_2d.c
 * and measured byte-exact at 8, 16 and 32 bpp on M-GB8KRE
 * (docs\decisions\2026-11-04-rs690-2d-write-probe.md). The Radeon 2D engine,
 * not the Rage 128's: other pitch-offset units, GPU addresses, another idle
 * register. No Direct3D engine, so d3d_select.c gives this type none.
 */
#define V9X_DD_ENGINE_TYPE_ATI_RS690    14ul
/*
 * ATI R6xx async DMA engine (engines\eng_r6.c): solid fill and screen copy
 * as linear VRAM runs, one COPY a row, through a ring in VRAM behind the
 * 64 KiB register BAR. Evergreen's engine by descent, with other packets,
 * no constant fill, and ordering rules of its own, measured on an HD 2600
 * XT (docs\decisions\2026-11-13-rv630-dma-write-probe.md); the plans are
 * src\chipsets\ati\r600\r6_dma.c's. No Direct3D engine, so d3d_select.c
 * gives this type none.
 */
#define V9X_DD_ENGINE_TYPE_ATI_R600     15ul
/*
 * NVIDIA GT218 (NV50 family, nouveau's NVA8) 2D engine
 * (engines\eng_nv50.c): solid fill and screen copy through class 502D
 * on one PFIFO channel in IB mode, its structures in a reserve at the
 * top of the BAR1 mapping, built by src\chipsets\nvidia\gt218\
 * (nv50_chan.c, nv50_grctx.c, nv50_init.c). Measured exact at 8, 16 and
 * 32 bpp, overlapping copies included, on M-BXMFA8
 * (docs\decisions\2026-11-14-gt218-502d-engine-measurements.md). No
 * Direct3D engine, so d3d_select.c gives this type none.
 */
#define V9X_DD_ENGINE_TYPE_NV50         16ul
/*
 * ATI Radeon 9250 / 9200SE (RV280) 2D engine (engines\eng_rv280.c): the
 * RS690's legacy Radeon 2D builder (src\chipsets\ati\rs690\rs690_2d.c),
 * direct register writes with the CP's queues off, with the pre-R300
 * destination-cache flush (RB3D_DSTCACHE_CTLSTAT) and MC_FB_LOCATION for
 * the frame buffer's GPU address. Measured byte-exact at 8, 16 and 32 bpp
 * on M-HNBJNV (docs\decisions\2026-11-15-rv280-2d-write-probe.md). No
 * Direct3D engine yet, so d3d_select.c gives this type none.
 */
#define V9X_DD_ENGINE_TYPE_ATI_RV280    17ul
/*
 * ATI Radeon X1300 (RV515, R500 class): the RS690's engine
 * (engines\eng_rs690.c) for 2D, flips (rs690_scanout.c) and Direct3D
 * (d3d\d3d_rs690.c), with the 3D init and every state list built by
 * src\chipsets\ati\rv515\rv515_3d.c - the RS690 builder's lists through
 * the R500 fixup, with R500 rasterizer setup and fragment programs. A type
 * of its own because every capability bit is taken and the HAL must know
 * the R500 before it writes 3D state. 2D measured byte-exact at 8, 16 and
 * 32 bpp, the 3D state's probes all passing at 16 and 32 bpp, on M-5CAPM3
 * (docs\decisions\2026-11-21-rv515-2d-write-probe.md, -tl-state.md).
 */
#define V9X_DD_ENGINE_TYPE_ATI_RV515    18ul
/*
 * NVIDIA GeForce FX 5200 (NV34, NV30 generation) 2D engine
 * (engines\eng_nv34.c): solid fill and screen copy through one PFIFO
 * channel in DMA mode, its push buffer in a reserve at the top of the
 * mapped window and its objects in instance memory, after xf86-video-nv's
 * NV30 bring-up (src\chipsets\nvidia\nv34\nv34_2d.c). Measured exact at
 * 8, 16 and 32 bpp (32 bpp's top byte written 0) on M-28DFMK
 * (docs\decisions\2026-12-06-nv34-2d-engine-writes.md). The NV04-style
 * engine NV4 to NV40 share, not the RIVA 128's NV3 or the Tesla's. No
 * Direct3D engine, so d3d_select.c gives this type none.
 */
#define V9X_DD_ENGINE_TYPE_NV34         19ul
/*
 * AMD Cezanne (GC 9.3, SoC15): SDMA 4.1 for DirectDraw fill and copy
 * (engines\eng_soc15.c), its microcode and the CP's loaded through the PSP
 * once a session (soc15\psp12.c), the SMU's DisableGfxOff and PowerUpSdma
 * sent first; flips through DCN 2.1's HUBP0 (engines\soc15_scanout.c). A
 * type of its own, not ATI_VI: the microcode path, the SDMA registers and
 * the packets' counts all differ. Ran on M-VEYK4N at boots 90-92 as type
 * 19, renumbered when main gave 19 to the NV34
 * (docs\decisions\2026-12-06-cezanne-psp-ring.md).
 */
#define V9X_DD_ENGINE_TYPE_ATI_SOC15    20ul
/*
 * ATI Radeon X600 (RV380, R300 class): the RS690's engine
 * (engines\eng_rs690.c) for 2D and Direct3D (d3d\d3d_rs690.c), the
 * RS690's 3D init with one pipe, mip chains at the X1300's 32-byte rows,
 * the frame buffer's GPU base from MC_FB_LOCATION, and flips through the
 * legacy CRTC (engines\rv280_scanout.c) rather than D1GRPH. A type of its
 * own because the HAL must know the chip for each of those. 2D measured
 * byte-exact at 8, 16 and 32 bpp, the RS690's 3D probe passing all 36
 * judged tests at 16 and 32 bpp, on M-NZHWBR
 * (docs\decisions\2026-12-08-rv380-x600-survey.md, -3d-probe.md).
 */
#define V9X_DD_ENGINE_TYPE_ATI_RV380    21ul
/*
 * A virtual adapter's Bochs DISPI (the vm family on QEMU, VirtualBox's
 * VBoxVGA): no drawing engine, only flips, by the X and Y offset
 * registers (engines\vm_scanout.c). The HAL resolves no engine ops for
 * it, so blits stay on the CPU. Claimed only while DISPI is the interface
 * the family drives; VMware's SVGA II answers NONE.
 */
#define V9X_DD_ENGINE_TYPE_VM_DISPI     22ul
/*
 * VMware's SVGA II with 3D turned on in the virtual machine: SVGA3D's
 * guest-backed objects through the FIFO (engines\eng_svga.c, whose header
 * says what each descriptor field carries for it; d3d\d3d_svga.c). Render
 * targets and Z buffers are cleared on the host and every other Blt is the
 * CPU's; no flips. Claimed only once the adapter has said it has 3D and the
 * mini-VDD has given the guest RAM its surfaces need.
 */
#define V9X_DD_ENGINE_TYPE_VM_SVGA3D    23ul
/*
 * NVIDIA Fermi (the GeForce GT 630, a GF108): no drawing engine yet, only
 * flips, through the GT218's VGA start address (engines\eng_nv50.c). A type
 * of its own because NV50 builds a Tesla channel through BAR0, which this
 * chip does not have. The HAL resolves no engine ops for it and
 * d3d_select.c gives it none, so everything is drawn by the CPU
 * (docs\plans\nvidia-gf108-gt630.md).
 */
#define V9X_DD_ENGINE_TYPE_GF100        24ul
/*
 * NVIDIA GA102 (the GeForce RTX 3080): DirectDraw fills and copies on a
 * copy engine (engines\eng_ga102.c), and flips through the same registers
 * as NV50 (engines\eng_nv50.c). No Direct3D of its own
 * (docs\plans\nvidia-ga102-rtx3080.md).
 */
#define V9X_DD_ENGINE_TYPE_GA102        25ul

#define V9X_DD_ENGINE_CAP_SOLID_FILL    0x00000001ul
#define V9X_DD_ENGINE_CAP_SCREEN_COPY   0x00000002ul
#define V9X_DD_ENGINE_CAP_FLIP          0x00000004ul
#define V9X_DD_ENGINE_CAP_VBLANK        0x00000008ul
#define V9X_DD_ENGINE_CAP_D3D           0x00000010ul
/*
 * Serve Direct3D from the CPU rasterizer rather than from the chip.
 *
 * Set by the 16-bit driver when [Velocity9x] Direct3D selects the software
 * mode, on any chip, and never by a chip module - no silicon has this
 * capability, the driver does. It is what the 32-bit HAL selects the software
 * V9X_D3D_ENGINE_OPS on, and it implies V9X_DD_ENGINE_CAP_D3D so that the
 * existing clamp keeps publishing the Direct3D tables.
 *
 * That makes this word carry a mode decision and not only a chip fact, which
 * is a departure from the header comment above - and the departure predates
 * this bit: mode 1 already clears CAP_D3D from a user setting. The rule that
 * survives is the useful one: the 16-bit side is the single authority on what
 * may be advertised, whether it is reading silicon or a setting.
 */
#define V9X_DD_ENGINE_CAP_D3D_SOFTWARE  0x00000020ul
/*
 * Two passes over one triangle, blended together, produce the right answer on
 * this part.
 *
 * A chip fact, and the first one this word has carried that is a negative. The
 * engine synthesises trilinear filtering that way - level N, then level N+1
 * blended over it at the LOD fraction - and on the emulated ViRGE/DX the
 * result is a clean mix of the two levels, three times over. On the S3
 * Trio3D/2X it is not: the second pass lands wrong, and it does so on a boot
 * where every single-pass alpha blend the probe can measure is correct
 * (docs\decisions\2026-09-04-the-trilinear-two-pass-and-a-retraction.md).
 *
 * The bit is deliberately about the two-pass form and not about alpha. An
 * earlier version of it said the part could not blend at all; a controlled A/B
 * on one machine, two boots apart, disproved that and is recorded in the
 * decision above. What survives the A/B is only this: on a part without this
 * bit, trilinear has to degrade to a filter the chip does in one pass rather
 * than emit a second pass whose result is wrong.
 */
#define V9X_DD_ENGINE_CAP_S3D_TWO_PASS  0x00000040ul
/*
 * A draw with TEXTURE_UNLIT and the alpha field enabled keeps its texel's
 * colour on this part.
 *
 * The ViRGE/DX does. The Trio3D/2X samples the texel's alpha, honours it, and
 * drops the colour: an opaque texel draws black over whatever was there, while
 * an alpha-zero texel correctly leaves the destination alone. Measured over
 * eight cells crossing depth, filter and shade mode, where depth and filter
 * made no difference and the shade mode made all of it
 * (docs\decisions\2026-09-04-an-unlit-blend-loses-its-texture-on-the-trio3d.md).
 *
 * TEXTURE_UNLIT *without* the alpha field is correct on both parts, so this is
 * about the pair and not about the unlit path in general.
 */
#define V9X_DD_ENGINE_CAP_S3D_UNLIT_ALPHA 0x00000080ul

/*
 * Let the CPU rasterizer sample a texture that lives in system memory.
 *
 * Set by the 16-bit driver from [Velocity9x] D3DSoftSysMem, and meaningless
 * without V9X_DD_ENGINE_CAP_D3D_SOFTWARE beside it: no chip samples system
 * memory, the CPU does.
 *
 * Off by default, and the default is the conservative one rather than the
 * fast one. The software engine has always refused a DDSCAPS_SYSTEMMEMORY
 * texture, because it reaches a texture through the framebuffer aperture and
 * a system-memory surface is not in it. That refusal costs: every textured
 * pixel then reads one or four texels through the PCI aperture, and the same
 * synthetic scenes measured about twice as slow against a video-memory
 * target as against a RAM one on the 86Box guests
 * (docs\decisions\2026-09-10-rasterizer-texel-units-and-bilinear.md).
 *
 * What the bit buys is the *option*, published to DirectDraw as
 * D3DDEVCAPS_TEXTURESYSTEMMEMORY, so the runtime may place a texture where
 * the CPU can read it cheaply. What it costs is the containment check: a
 * video-memory texture is bounded against the aperture, and a system-memory
 * one can only be bounded by its own pitch and extent. That is why it is a
 * setting and not the default, and why the default stays where the evidence
 * is (docs\plans\software-rasterizer-scalar-fixes.md, the non-scalar finding).
 */
#define V9X_DD_ENGINE_CAP_D3D_SOFT_SYSMEM 0x00000100ul
/*
 * The Intel flip goes through the ring (MI_DISPLAY_FLIP) rather than a
 * plane-base register write. Stamped beside CAP_FLIP whenever the ring is
 * up; the HAL falls back to the register write without the ring.
 * docs\plans\intel-gen3-ring-flip.md.
 */
#define V9X_DD_ENGINE_CAP_FLIP_RING     0x00000200ul
/* Gen3 runtime streams may return after publishing RING_TAIL. This policy
 * bit is set with runtime 3D unless IntelAsyncSubmit reads 0 (2026-10-01).
 * The descriptor's existing caps word carries it without growing the shared
 * block. */
#define V9X_DD_ENGINE_CAP_ASYNC_SUBMIT  0x00000400ul
/*
 * The user's [Velocity9x] VSync setting, as two policy bits. Neither set is
 * the application's choice, today's behaviour. Stamped by the 16-bit driver
 * on every chip, in both places that build this word, and read by the HAL's
 * flip path through include\velocity9x\vsync.h. A policy bit removes or
 * forces a wait; it grants no flip the chip cannot do.
 * docs\plans\vsync-off-setting.md.
 */
#define V9X_DD_ENGINE_CAP_VSYNC_ON      0x00000800ul
#define V9X_DD_ENGINE_CAP_VSYNC_OFF     0x00001000ul
/*
 * The DirectX 6 driver interface: GUID_D3DCallbacks3 (DrawPrimitives2),
 * GUID_ZPixelFormats and the DX6 extended caps, which together are what the
 * Direct3D 8 runtime needs before it uses hardware at all
 * (src\display32\d3d\d3d_dp2.h). Policy bits from [Velocity9x]
 * Direct3DDdi, stamped by the 16-bit driver only beside CAP_D3D and in both
 * places that build this word:
 *
 *   D3D_DP2      DDI 6 may be offered. Set unless Direct3DDdi=5.
 *   D3D_DP2_ALL  offer it to every process (Direct3DDdi=6). Since
 *                2026-12-10 the 32-bit side does that with D3D_DP2 alone,
 *                so this bit no longer changes the answer.
 *
 * With D3D_DP2 the 32-bit side answers per process, when the runtime
 * negotiates (v9x_d3d_dp2_for_process in d3d_core.c): DDI 5 for a program
 * [Velocity9x.Direct3DDdi] lists with 5, DrawPrimitives2 for every other.
 * Until 2026-12-10 an engine with one texture stage gave DDI 6 only to a
 * program that had loaded D3D8.DLL, because DDI 6 is not a feature beside
 * the DX5 path but a replacement for it: a runtime that finds
 * DrawPrimitives2 sends a DX5 game through it as well, which cost
 * Half-Life 30 % before the Clear2 fix
 * (docs\decisions\2026-10-06-ddi6-runtime-call-rate.md). But dxdiag and
 * 3DMark 2001 SE open DirectDraw before loading D3D8.DLL and then had no
 * Direct3D 8 hardware device at all
 * (docs\issues\2026-12-10-dx8-unavailable-when-ddraw-precedes-d3d8.md).
 */
#define V9X_DD_ENGINE_CAP_D3D_DP2       0x00002000ul
#define V9X_DD_ENGINE_CAP_D3D_DP2_ALL   0x00004000ul
/*
 * Intel Gen3: this part samples a mip chain with every level stacked below
 * the one before, the 915's layout, rather than the 945's level-2-beside-
 * level-1. A chip identity bit, stamped by the 915GM's descriptor only;
 * MAP_STATE has no field that selects it. Desk evidence (Mesa's is_i945),
 * unmeasured on a 915: docs\decisions\2026-10-08-intel-915gm-gma900-support.md.
 */
#define V9X_DD_ENGINE_CAP_I9XX_MIP_STACKED 0x00008000ul
/*
 * Matrox: this part has the 32-bit Z buffer (ZWIDTH 32, the DRn_Z32
 * registers at 2C50h on), so the HAL may offer the 32-bit depth record. A
 * chip capability, stamped by the MGA-2164W's descriptor only. The
 * Mystique shares the MGA type and texture engine but has a 16-bit Z
 * buffer (MGA-1064SG specification 1-4), and its register map reserves
 * 2C4Ch-2CFFh; without this bit the HAL selects the Z16-only engine
 * (docs\decisions\2026-10-19-mystique-texture-interface.md).
 */
#define V9X_DD_ENGINE_CAP_MGA_DEPTH32   0x00010000ul
/*
 * Intel Gen3: this part's display watermarks are not in FW_BLC (20D8h), so
 * the HAL must not write it. Pineview's are the self-refresh fields of
 * DSPFW1 and DSPFW3: i915's pnv_update_wm writes those and never FW_BLC,
 * and no document says what 20D8h is on this part. A chip identity bit,
 * stamped by the Pineview descriptor only. Desk evidence (Linux 6.6
 * i9xx_wm.c): docs\plans\intel-pineview-gma3150.md, item 2.
 */
#define V9X_DD_ENGINE_CAP_I9XX_NO_FW_BLC 0x00020000ul
/*
 * Intel: this part is Gen4 (the GM965's GMA X3100). It shares the Gen3
 * engine type for the ring and the 2D blitter, whose commands carry over,
 * and has no Gen3 3D command set: Direct3D selects the Gen4 engine
 * (d3d_g4.c) and the Gen3 one refuses. A chip identity bit, stamped by the
 * GM965 descriptor only (docs\decisions\2026-10-20-gm965-ring-and-
 * blits.md).
 */
#define V9X_DD_ENGINE_CAP_I9XX_GEN4     0x00040000ul
/*
 * Intel: this INTEL_GEN75-type part is Ivy Bridge (Gen7, the HD 4000). It
 * shares Haswell's BCS ring, blitter and plane registers, but a linear
 * plane pans through PRI_LINOFF (70184h), a byte offset, where Haswell's
 * 701A4h is a pixel x and is IVB's tiled offset, ignored for a linear
 * surface (IVB PRM Vol 3 Pt 3 5.3). A chip identity bit, stamped by the
 * Ivy Bridge descriptor (docs\plans\intel-ivybridge-gen7.md), and by Sandy
 * Bridge's for its plane, which i915 programs the same way; there it also
 * selects the Ivy Bridge ops table, whose batches the HAL builds with the
 * Gen6 builders when V9X_DD_ENGINE_CAP_GEN6_SNB is set beside it
 * (docs\plans\intel-sandybridge-direct3d.md).
 */
#define V9X_DD_ENGINE_CAP_GEN7_IVB      0x00080000ul
/*
 * Intel: this INTEL_GEN3-type part is Gen5 (Ironlake). It runs the Gen3
 * ring and blits as the GM965 does, and its CPU display keeps the plane,
 * pipe timing and line registers at the Gen4 offsets, the plane base split
 * into DSPSURF and DSPLINOFF. What it does not keep: PIPESTAT (70024h),
 * the Gen3 ISR (20ACh), the 61xxxh panel and fitter block, VGACNTRL at
 * 71400h and the FW_BLC watermarks; and 70040h is a 32-bit frame counter
 * rather than a high word over 70044h's low byte (Ironlake PRM Vol 3
 * Part 2 4.1). The scanout skips or re-reads those on this bit. A chip
 * identity bit, stamped by the Ironlake descriptor only
 * (docs\decisions\2026-10-22-ironlake-igma-flips.md).
 */
#define V9X_DD_ENGINE_CAP_I9XX_GEN5     0x00100000ul
/* The INTEL_GEN3-type parts whose 3D is the Gen4 engine (d3d_g4.c), with
 * its Gen5 encodings on I9XX_GEN5: the Gen3 3D engine is never theirs. */
#define V9X_DD_ENGINE_CAPS_I9XX_G4_3D \
    (V9X_DD_ENGINE_CAP_I9XX_GEN4 | V9X_DD_ENGINE_CAP_I9XX_GEN5)
/*
 * A DIAGNOSTIC: capture the DrawPrimitives2 calls of the next Direct3D
 * program to C:\V9XDIAG\V9XDP2R.BIN (src\display32\d3d\d3d_dp2_ring.h,
 * read with tools\diag\dp2ring.py). From [Velocity9x] Dp2Capture=1, only
 * beside D3D_DP2. The bring-up's other probe bits (1 to 64, 2026-10-06)
 * were removed on 2026-10-07 once DDI 6 worked; this one stayed because
 * it is how docs\decisions\2026-10-06-ddi6-runtime-call-rate.md was
 * measured.
 */
#define V9X_DD_ENGINE_CAP_DP2_CAPTURE   0x00200000ul
/*
 * Intel: this I9XX_GEN4 part is G4x (the G45's GMA X4500, the Q45's GMA
 * 4500). Its display and most of its 3D are the GM965's, so I9XX_GEN4 stays
 * beside it; Direct3D builds g4_3d.c's G4x encodings on it (PIPELINE_SELECT
 * sub-type 1, a 6-dword 3DSTATE_DEPTH_BUFFER). A chip identity bit, stamped
 * by the G4x descriptors only, from two DOS surveys and nothing run
 * (docs\decisions\2026-10-23-g4x-gma4500-from-surveys.md).
 */
#define V9X_DD_ENGINE_CAP_I9XX_G4X      0x00400000ul
/*
 * The engine serves DDI 8 (docs\plans\haswell-ddi8-pixel-shaders.md):
 * dd16.c then sets DDHALINFO_GETDRIVERINFO2 on the description it hands
 * DDRAW, without which the runtime never asks for D3DCAPS8, and the HAL
 * gives DirectX 8 and 9 programs DDI 8. Stamped by the Haswell open, and
 * from 2026-11-11 by the Gen3 one (gma950_hw16.c, not its Gen4 and Gen5
 * wrappers) for its pixel shaders (docs\plans\gen3-ps11-pixel-shaders.md);
 * no other chip's DirectX 8 changes.
 */
#define V9X_DD_ENGINE_CAP_D3D_DDI8      0x00800000ul
/*
 * AMD Evergreen: this part is Caicos (HD 7470, Linux's BTC generation),
 * not Cedar. Its CP takes CAICOS_pfp/me microcode, which differs from
 * Cedar's, and its evergreen_gpu_init and default state give the PS 128
 * threads (eg_3d.c). A chip identity bit, stamped by cedar_hw16.c's Caicos
 * row only (docs\decisions\2026-10-31-caicos-cp-microcode.md).
 */
#define V9X_DD_ENGINE_CAP_EG_CAICOS     0x01000000ul
/*
 * AMD Evergreen: this part is Juniper (HD 5770), not Cedar. Its CP takes
 * JUNIPER_pfp/me microcode and eight hardware contexts, its
 * evergreen_gpu_init and default state are Juniper's (four backends, a
 * vertex cache, eg_3d.c), and vertex buffers are synced through the vertex
 * cache. A chip identity bit, stamped by cedar_hw16.c's Juniper row only
 * (docs\decisions\2026-11-01-juniper-bring-up.md).
 */
#define V9X_DD_ENGINE_CAP_EG_JUNIPER    0x02000000ul
/*
 * AMD Evergreen engine on Trinity (HD 7660D, Linux's CHIP_ARUBA, Cayman's
 * generation), not an Evergreen part. Its DMA engine runs Evergreen's
 * packets at Evergreen's registers, but Linux's cayman_dma_resume does not
 * write DMA_MODE, so eng_eg.c does not either. A chip identity bit,
 * stamped by cedar_hw16.c's Trinity row only
 * (docs\decisions\2026-11-03-trinity-dma-write-probe.md).
 */
#define V9X_DD_ENGINE_CAP_EG_TRINITY    0x04000000ul
/*
 * AMD Evergreen: this part is Redwood (HD 5570/5550), not Cedar. Its CP
 * takes Cedar's PFP microcode (identical) with REDWOOD_me, eight hardware
 * contexts, Redwood's evergreen_gpu_init and default state (two backends,
 * a vertex cache, eg_3d.c), and vertex buffers synced through the vertex
 * cache, as Juniper's are. A chip identity bit, stamped by cedar_hw16.c's
 * Redwood row only. Not yet run on a card
 * (docs\decisions\2026-11-07-redwood-row-unmeasured.md).
 */
#define V9X_DD_ENGINE_CAP_EG_REDWOOD    0x08000000ul
/*
 * AMD SDMA engine (V9X_DD_ENGINE_TYPE_ATI_VI) on Mullins (Radeon R3E,
 * GCN 2, Linux's CIK), not Carrizo. SDMA0 takes Mullins' microcode and
 * CIK's golden values, and has no doorbell register to clear (eng_vi.c).
 * Its graphics CP is GFX7, brought up by vi_cp.c, and its shaders are
 * GCN 2's words (cik_shader.h). A chip identity bit, stamped by
 * mullins_hw16.c only (docs\decisions\2026-11-08-mullins-sdma-write-probe.md).
 */
#define V9X_DD_ENGINE_CAP_VI_MULLINS    0x10000000ul
/*
 * ATI R6xx engine (V9X_DD_ENGINE_TYPE_ATI_R600) on the RV610 (HD 2400
 * Pro), not the RV630. Its CP takes the RV630's PFP microcode (identical)
 * with RV610_me, four hardware contexts, one tile pipe, and has no vertex
 * cache: r600_gpu_init clears VC_ENABLE and vertex buffers are synced
 * through the texture cache (r6_3d.c). A chip identity bit, stamped by
 * cedar_hw16.c's RV610 row only.
 */
#define V9X_DD_ENGINE_CAP_R6_RV610      0x20000000ul
/*
 * AMD engine type V9X_DD_ENGINE_TYPE_ATI_VI on Oland (Radeon R7 240,
 * GCN 1, Linux's Southern Islands), not Carrizo. Its 2D engine is SI's
 * async DMA engine, Evergreen's at Evergreen's registers with no
 * microcode, so eng_vi.c starts that ring and emits si_dma.c's packets in
 * place of SDMA's. Its graphics CP is GFX6, which vi_cp.c drives in its
 * own mode (v9x_vi_cp_oland), the builders in their GFX6 mode, with
 * V9X_DD_ENGINE_CAP_D3D stamped beside it when the whole window is mapped.
 * A chip identity bit, stamped by oland_engine16.c only
 * (docs\plans\ati-oland-gfx6.md, ati-oland-gfx6-3d.md).
 */
#define V9X_DD_ENGINE_CAP_VI_OLAND      0x40000000ul
/*
 * Intel: this INTEL_GEN75-type part is Sandy Bridge (Gen6, the HD 3000),
 * which also carries V9X_DD_ENGINE_CAP_GEN7_IVB for its plane. The HAL
 * builds its render batches with the Gen6 builders (intel_snb_3d.h) when
 * it sees this bit. A chip identity bit, stamped by Sandy Bridge's engine
 * descriptor only (docs\plans\intel-sandybridge-direct3d.md).
 */
#define V9X_DD_ENGINE_CAP_GEN6_SNB      0x80000000ul

#endif /* VELOCITY9X_ENGINE_ABI_H */
