# One source list for both host compilers. Chipset sources remain derived from
# the family manifests; the only compiler-specific group is Watcom's x87 code.

function Get-V9xHostSourceNames {
    param(
        [Parameter(Mandatory = $true)][string]$RepoRoot,
        [Parameter(Mandatory = $true)][ValidateSet('Watcom', 'MSVC')]
        [string]$Compiler
    )

    . (Join-Path $PSScriptRoot 'family.ps1')
    $backendSourceNames = @(Get-V9xFamilies -RepoRoot $RepoRoot |
        ForEach-Object { @($_.Backend.Sources) } | Sort-Object -Unique)

    $sourceNames = @(
        'src\common\build.c',
        'src\common\backend_registry.c',
        'src\common\mode.c',
        'src\common\log.c',
        'src\common\resources.c',
        'src\common\vbe_parse.c',
        'src\common\vbe_modes.c',
        'src\common\vbe_cache.c',
        'src\common\edid.c',
        # HDMI audio: sink, timings, DTO, AVI infoframe.
        'src\common\display_audio.c',
        # EDID over a GPU's DDC lines by GPIO bit-banging.
        'src\common\atom_ddc.c',
        # The panel-mode slot patch for Intel video BIOSes.
        'src\common\vbios_panel.c',
        # The AtomBIOS VESA timing patch (route M on ATI).
        'src\common\atom_vesa.c',
        'src\common\nv_vbios.c',
        # How a scaled mode sits in what the monitor is sent.
        'src\common\image_fit.c',
        'src\common\mtrr.c',
        # The AtomBIOS command-table interpreter (Oland clocks).
        'src\common\atombios.c',
        # The PAT route to write-combining, where every MTRR pair is taken.
        'src\common\pat.c',
        # DirectDraw's own mapping of the frame buffer, on that route.
        'src\common\heap_alias.c',
        # The vbe screen shadow's rectangle arithmetic.
        'src\common\shadow.c',
        # 16 bpp modes converted to a 32 bpp screen.
        'src\common\convert16.c',
        # The Windows cursor drawn into flipped pages.
        'src\common\flip_cursor.c',
        'src\common\window_fit.c',
        'src\common\vram_probe.c',
        # V9XUPD.EXE's protocol text handling; the network half is Win32.
        'src\common\update_proto.c',
        # SHA-256, SHA-512 and Ed25519 for the updater's signed release
        # file, and the file's own framing.
        'src\common\sha256.c',
        'src\common\sha512.c',
        'src\common\ed25519.c',
        'src\common\update_release.c',
        # Deflate, CRC-32 and the zip reader the updater unpacks with.
        'src\common\crc32.c',
        'src\common\inflate.c',
        'src\common\zipread.c',
        # The INF subset an update applies.
        'src\common\update_inf.c',
        'src\common\d3dmode.c',
        'src\common\vsync.c',
        # The 16-colour trap repair's decision (V9xSyncModes).
        'src\common\mode_trap.c',
        # The first-logon switch to the display's own size (V9xSyncModes).
        'src\common\native_size.c',
        # Unpublished 32-bit texture layouts, for CanCreateSurface.
        'src\common\texfmt.c',
        'src\common\vbe_crtc.c',
        'src\common\donewait.c',
        'src\common\stallwait.c',
        'src\common\drawnote.c',
        'src\common\trace_fold.c',
        # When an appended diagnostic log rolls over to .OLD.
        'src\common\diag_log.c',
        'src\common\diag_identity.c',
        'src\common\i9xx_cover.c',
        'src\common\i9xx_depth.c',
        'src\common\i9xx_wm.c',
        'src\common\i9xx_pool.c',
        # A render target's footprint against stolen memory and the pool.
        'src\common\surface_range.c',
        # The flip-path frame grab: read plan, pixel decode, BMP, schedule.
        'src\common\frame_grab.c',
        # Source colour-keyed blits, the CPU path behind DDBLT_KEYSRC.
        'src\common\blt_key.c',
        # Masked 32-bit fills, the CPU path behind depth- or stencil-only
        # clears of a D24S8 cell.
        'src\common\blt_mask.c',
        'src\common\blt_present.c',
        # Haswell config-space decode: stolen, GTT, BARs, aperture, PTE.
        'src\chipsets\intel\hsw_config.c',
        # Haswell EU instruction encoder and 3D packet/state builders.
        'src\chipsets\intel\hsw_eu.c',
        'src\chipsets\intel\hsw_3d.c',
        'src\chipsets\intel\hsw_blt_pack.c',
        # Sandy Bridge (Gen6) 3D packet and state builders.
        'src\chipsets\intel\snb_3d.c',
        # Haswell vertex kernels generated from a T&L key.
        'src\chipsets\intel\hsw_vs.c',
        # Haswell vertex kernels from Direct3D 8 vertex shaders.
        'src\chipsets\intel\hsw_vs11.c',
        # Haswell pixel shader 1.0/1.1 kernels.
        'src\chipsets\intel\hsw_ps11.c',
        # Haswell pixel shader 2.0 kernels (Haswell PS 2.0/3.0 step H2).
        'src\chipsets\intel\hsw_ps20.c',
        # Haswell pipelined render submission: slots, sequences, signatures.
        'src\chipsets\intel\hsw_pipe.c',
        # Haswell DirectX 9 vertices read in place, and the engine arena.
        'src\chipsets\intel\hsw_fetch.c',
        # Gen7 and Gen7.5 render workarounds: i915's lists, no I/O.
        'src\chipsets\intel\hsw_wa.c',
        # Haswell primary-plane scanout arithmetic (Phase F3).
        'src\chipsets\intel\hsw_display.c',
        # Built-in panel controls: the profile string and the Haswell
        # backend's register sequences (docs\plans\panel-controls.md).
        'src\common\panel_profile.c',
        'src\chipsets\intel\gm45_panel.c',
        'src\chipsets\intel\hsw\hsw_panel.c',
        'src\chipsets\intel\hsw\hsw_gamma.c',
        # Gen4 (GM965) 3D state and command builders, EU encoder and kernels.
        'src\chipsets\intel\g4_3d.c',
        'src\chipsets\intel\g4_eu.c',
        # PE32 export-by-ordinal walk over a bounded byte range; the HAL's
        # route to KERNEL32's Win16-mutex ordinals.
        'src\common\pe_export.c',
        # PE32 import-slot walk, same terms; the HAL's process-exit watch.
        'src\common\pe_import.c',
        # Shared Mach64 FIFO, wait, reset/replay and coherence policy.
        'src\chipsets\ati\mach64_engine.c',
        # Mach64 draw acceptance: the measured Phase 4 boundary.
        'src\chipsets\ati\mach64_policy.c',
        # Mach64 draw state and setup packets built on the proven builders.
        'src\chipsets\ati\mach64_draw.c',
        # Rage II (264GT2C) trapezoid register encoding: no setup engine.
        'src\chipsets\ati\mach64_crtc.c',
        # Rage 128 scanout start and flip status.
        'src\chipsets\ati\rage128\r128_crtc.c',
        # Radeon 9250 (RV280) scanout start and flip status.
        'src\chipsets\ati\rv280\rv280_crtc.c',
        # Radeon 9250 (RV280) R200 3D register values.
        'src\chipsets\ati\rv280\rv280_3d.c',
        # Rage 128 bus-master ring placement and free space.
        'src\chipsets\ati\rage128\r128_ring.c',
        'src\chipsets\ati\rage2_trap.c',
        # SiS 6326 2D engine: fill and copy register values, no I/O.
        'src\chipsets\sis\sis6326_engine.c',
        # SiS 6326 3D engine: one triangle's register values, no I/O.
        'src\chipsets\sis\sis6326_3d.c',
        # MGA-2064W drawing engine: fill and copy register values, no I/O.
        'src\chipsets\matrox\mga_engine.c',
        # Which BAR is the control aperture, from the prefetch bits; no I/O.
        'src\chipsets\matrox\mga_bars.c',
        # MGA-2164W 3D: trapezoid register values and the engine model, no I/O.
        'src\chipsets\matrox\mga_3d.c',
        # MGA-2164W triangle setup into trapezoids, on the measured walk.
        'src\chipsets\matrox\mga_setup.c',
        # Rage II triangle setup into trapezoids, on the measured edge walk.
        'src\chipsets\ati\rage2_setup.c',
        'src\chipsets\ati\rage2_draw.c',
        # VSA-100 memory, tile-boundary and PLL decodes; no I/O.
        'src\chipsets\tdfx\vsa100_decode.c',
        # VSA-100 2D engine: fill and copy register values, no I/O.
        'src\chipsets\tdfx\tdfx_2d.c',
        # Glide's EXT_HWC escape: request decode and reply, no I/O.
        'src\chipsets\tdfx\tdfx_hwc.c',
        # VSA-100 3D: setup-unit and pipeline register values, no I/O.
        'src\chipsets\tdfx\tdfx_3d.c',
        # RIVA 128 2D engine: bring-up, fill and copy writes, no I/O.
        'src\chipsets\nvidia\nv3_2d.c',
        # GeForce FX 5200 2D engine: bring-up, fill and copy words, no I/O.
        'src\chipsets\nvidia\nv34\nv34_2d.c',
        # GeForce FX 5200 3D engine: object, setup and draw words, no I/O.
        'src\chipsets\nvidia\nv34\nv34_3d.c',
        # RIVA 128 3D: the D3D object's state, vertex and texture words.
        'src\chipsets\nvidia\nv3_3d.c',
        # GT218 PGRAPH context program generator (nouveau's), no I/O.
        'src\chipsets\nvidia\gt218\nv50_grctx.c',
        # GT218 channel, VM, objects and 2D pushbuffer words, no I/O.
        'src\chipsets\nvidia\gt218\nv50_chan.c',
        # GA102 channel, page directory and copy engine words, no I/O.
        'src\chipsets\nvidia\ga102\ga102_chan.c',
        # GA102 split of the BIOS's 16 MiB, no I/O.
        'src\chipsets\nvidia\ga102\ga102_fb.c',
        # GA102 3D for the plan's Step 0: shaders, builders, file check.
        'src\chipsets\nvidia\ga102\ga102_shader.c',
        'src\chipsets\nvidia\ga102\ga102_3d.c',
        'src\chipsets\nvidia\ga102\ga102_d3d.c',
        'src\chipsets\nvidia\ga102\ga102_ps11.c',
        'src\chipsets\nvidia\ga102\ga102_ps20.c',
        'src\chipsets\nvidia\ga102\ga102_files.c',
        'src\chipsets\nvidia\ga102\ga102_gr.c',
        # GA102 3D start-up, its registers and memory given by the caller.
        'src\chipsets\nvidia\ga102\ga102_wpr.c',
        'src\chipsets\nvidia\ga102\ga102_start.c',
        # GT218 2D pushbuffer words, split from the channel builder.
        'src\chipsets\nvidia\gt218\nv50_2d.c',
        # GT218 register bring-up as an ordered list, no I/O.
        'src\chipsets\nvidia\gt218\nv50_init.c',
        # G96 core and shader reclock as a register list, no I/O.
        'src\chipsets\nvidia\gt218\nv50_clk.c',
        # GT218 Tesla 3D setup push and EXA's programs, no I/O.
        'src\chipsets\nvidia\gt218\nv50_3d.c',
        # GT218 Tesla shader instruction encoder, no I/O.
        'src\chipsets\nvidia\gt218\nv50_shader.c',
        # GT218 pixel shader 1.x translator, no I/O.
        'src\chipsets\nvidia\gt218\nv50_ps11.c',
        # GT218 Direct3D programs, state and vertices, no I/O.
        'src\chipsets\nvidia\gt218\nv50_d3d.c',
        # GT218 engine reserve placement, no I/O.
        'src\chipsets\nvidia\gt218\gt218_reserve.c',
        # GT218 row blocks and tiled Z/colour placement, no I/O.
        'src\chipsets\nvidia\gt218\nv50_rblock.c',
        # GT218 display start through the VGA CRTC emulation, no I/O.
        'src\chipsets\nvidia\gt218\nv50_crtc.c',
        # GF108 heap and memory size, no I/O.
        'src\chipsets\nvidia\gf108\gf108_fb.c',
        # GF108 channel, page tables, copy engine words and microcode, no I/O.
        'src\chipsets\nvidia\gf108\gf108_chan.c',
        'src\chipsets\nvidia\gf108\gf108_ce_fw.c',
        # GF108 graphics start-up, its lists and microcode, 2D words, no I/O.
        'src\chipsets\nvidia\gf108\gf108_gr.c',
        'src\chipsets\nvidia\gf108\gf108_gr_lists.c',
        'src\chipsets\nvidia\gf108\gf108_gr_fw.c',
        'src\chipsets\nvidia\gf108\gf108_2d.c',
        # GF108 Direct3D: the GA102's builders under its names, no I/O.
        'src\chipsets\nvidia\gf108\gf108_shader.c',
        'src\chipsets\nvidia\gf108\gf108_3d.c',
        'src\chipsets\nvidia\gf108\gf108_d3d.c',
        'src\chipsets\nvidia\gf108\gf108_ps11.c',
        'src\chipsets\nvidia\gf108\gf108_vs.c',
        'src\chipsets\nvidia\gf108\gf108_clk.c',
        # Rage 128 2D engine: init, fill and copy register values, no I/O.
        'src\chipsets\ati\rage128\r128_2d.c',
        # Rage 128 3D: CCE state and primitive packet streams, no I/O.
        'src\chipsets\ati\rage128\r128_3d.c',
        # RS690 2D engine: init, fill and copy register values, no I/O.
        'src\chipsets\ati\rs690\rs690_2d.c',
        'src\chipsets\ati\rs690\rs690_memory.c',
        # RS690 3D engine: init, colour-buffer state and draws by register
        # writes, no I/O.
        'src\chipsets\ati\rs690\rs690_3d.c',
        # RS690 command ring: start, stop and packets, no I/O.
        'src\chipsets\ati\rs690\rs690_ring.c',
        'src\chipsets\ati\rs690\rs690_cp_microcode.c',
        # R500 fragment programs: instruction words, no I/O.
        'src\chipsets\ati\rv515\r500_fp.c',
        # RV515 3D: the RS690 lists through the R500 fixup, R500 programs.
        'src\chipsets\ati\rv515\rv515_3d.c',
        # DCE4 HDMI audio: the register list, no I/O.
        'src\chipsets\ati\evergreen\eg_audio.c',
        # DCN 2.1 DP audio (Cezanne): the register list, no I/O.
        'src\chipsets\ati\soc15\dcn21_audio.c',
        # Cezanne PSP: ring frames, commands, firmware cuts, no I/O.
        'src\chipsets\ati\soc15\psp12.c',
        # Cezanne GFXHUB: gart_enable's register list, no I/O.
        'src\chipsets\ati\soc15\gfxhub9.c',
        # Cezanne SDMA 4.1: Evergreen's DMA plans as SDMA packets, no I/O.
        'src\chipsets\ati\soc15\sdma41.c',
        # Cezanne CP: the bring-up register list and first ring, no I/O.
        'src\chipsets\ati\soc15\gfx9_cp.c',
        'src\chipsets\ati\soc15\gfx9_clear_state.c',
        # Cezanne DCN 2.1 flips: the address arithmetic, no I/O.
        'src\chipsets\ati\soc15\dcn21_scanout.c',
        # The DCE Radeons' hardware pointer: image and position, no I/O.
        'src\chipsets\ati\dce_cursor.c',
        # Cezanne 256 colours: the palette's number formats and layout, no I/O.
        'src\chipsets\ati\soc15\dcn21_palette.c',
        'src\chipsets\ati\soc15\cezanne_palette16.c',
        # Cezanne DCN 2.1 overlay: where a rectangle lands, no I/O.
        'src\chipsets\ati\soc15\dcn21_overlay.c',
        # Cezanne depth buffers: GFX9's SW_4KB_Z layout, no I/O.
        'src\chipsets\ati\soc15\gfx9_zorder.c',
        # Cezanne DXT textures: GFX9's SW_4KB_S layout, no I/O.
        'src\chipsets\ati\soc15\gfx9_standard.c',
        # Cezanne microcode (generated from linux-firmware), data only.
        'src\chipsets\ati\soc15\cezanne_microcode.c',
        # Evergreen async DMA: fill and copy packets, no I/O.
        'src\chipsets\ati\evergreen\eg_dma.c',
        # R6xx async DMA: fill and copy plans, no I/O.
        'src\chipsets\ati\r600\r6_dma.c',
        # R6xx shader words: the solid VS and PS, no I/O.
        'src\chipsets\ati\r600\r6_shader.c',
        # R6xx PM4 streams: RV630 gpu_init, default state, a solid draw.
        'src\chipsets\ati\r600\r6_3d.c',
        # Evergreen CP microcode (generated from linux-firmware), data only.
        'src\chipsets\ati\evergreen\eg_cp_microcode.c',
        # Evergreen shader words and the bring-up shaders, no I/O.
        'src\chipsets\ati\evergreen\eg_shader.c',
        # TeraScale pixel shader 1.x programs
        # (docs\plans\ati-terascale-ps11.md), no I/O.
        'src\chipsets\ati\terascale\ts_ps11.c',
        # And 2.0 ones (docs\plans\ati-terascale-dx9.md), no I/O.
        'src\chipsets\ati\terascale\ts_ps20.c',
        # Evergreen PM4 streams: CP bring-up, default state, a batch.
        'src\chipsets\ati\evergreen\eg_3d.c',
        # Cayman (Trinity) shader words and the bring-up shaders, no I/O.
        'src\chipsets\ati\cayman\cm_shader.c',
        # Cayman (Trinity) engine configuration: gpu_init's writes, no I/O.
        'src\chipsets\ati\cayman\cm_3d.c',
        # Carrizo SDMA: Evergreen's DMA plans as SDMA packets, no I/O.
        'src\chipsets\ati\vi\vi_sdma.c',
        # Carrizo SDMA microcode (generated from linux-firmware), data only.
        'src\chipsets\ati\vi\vi_sdma_microcode.c',
        # Mullins SDMA microcode (generated from linux-firmware), data only.
        'src\chipsets\ati\cik\cik_sdma_microcode.c',
        # Oland (SI): Evergreen's DMA plans as SI DMA packets, no I/O.
        'src\chipsets\ati\si\si_dma.c',
        # Carrizo: the sclk level to ask the SMU for, no I/O.
        'src\chipsets\ati\vi\carrizo_sclk.c',
        # Oland: the clock targets from the VBIOS's PowerPlay, no I/O.
        'src\chipsets\ati\si\si_clocks.c',
        # Trinity: the engine-clock target from the VBIOS's PowerPlay, no I/O.
        'src\chipsets\ati\cayman\tn_clocks.c',
        # Evergreen / Northern Islands: clock and VDDC targets from the
        # VBIOS's PowerPlay and VoltageObjectInfo, no I/O.
        'src\chipsets\ati\evergreen\eg_clocks.c',
        # Turks: the memory sequencer's microcode load through register
        # callbacks, and the microcode (generated), no I/O of its own.
        'src\chipsets\ati\evergreen\eg_mc_seq.c',
        'src\chipsets\ati\evergreen\eg_mc_microcode.c',
        # Oland graphics microcode (generated from linux-firmware), data
        # only.
        'src\chipsets\ati\si\si_gfx_microcode.c',
        # Oland: gpu_init's list (generated golden and tile tables), data
        # and no I/O.
        'src\chipsets\ati\si\si_gpu_init.c',
        'src\chipsets\ati\si\si_gpu_init_tables.c',
        # Oland: the SI clear state and the start of the 3D stream.
        'src\chipsets\ati\si\si_clear_state.c',
        'src\chipsets\ati\si\si_3d.c',
        # Oland: the TL vertex shader with MUBUF loads in place of FLAT.
        'src\chipsets\ati\si\si_shader.c',
        # Mullins: GCN 3 shader words rewritten as GCN 2, no I/O.
        'src\chipsets\ati\cik\cik_shader.c',
        # Mullins: gpu_init's list and the CI clear state, data and no I/O.
        'src\chipsets\ati\cik\cik_gpu_init.c',
        'src\chipsets\ati\cik\cik_gpu_init_tables.c',
        'src\chipsets\ati\cik\cik_clear_state.c',
        'src\chipsets\ati\cik\cik_3d.c',
        # Carrizo GCN 3 shader words and the bring-up shaders, no I/O.
        'src\chipsets\ati\vi\vi_shader.c',
        # GCN pixel shader 1.x programs (docs\plans\ati-gcn-ps11.md), no I/O.
        'src\chipsets\ati\vi\vi_ps11.c',
        # GCN pixel shader 2.0 programs (directx9c-shader-model-3.md
        # step 3a), no I/O.
        'src\chipsets\ati\vi\vi_ps20.c',
        # Carrizo PM4 streams: CP start with the clear state, a solid draw.
        'src\chipsets\ati\vi\vi_3d.c',
        # Carrizo clear-state registers (generated from Linux), data only.
        'src\chipsets\ati\vi\vi_clear_state.c',
        # Carrizo engine configuration: Linux's golden and tile tables
        # (generated) and gpu_init's writes as one list, no I/O.
        'src\chipsets\ati\vi\vi_gpu_init.c',
        'src\chipsets\ati\vi\vi_gpu_init_tables.c',
        'tests\host\test_pe_export.c',
        'tests\host\test_pe_import.c',
        # The generated OpenGL dispatch table (gl_dispatch_gen.h beside the
        # executable), asserted against the two reference headers' order.
        'tests\host\test_gl_dispatch.c',
        # Intel Gen3 read-only fingerprint decoding; no MMIO access here.
        'src\chipsets\intel\i9xx_mmio.c',
        # Scanline/frame-counter summary; the HAL reads, this counts.
        'src\chipsets\intel\i9xx_scanline.c',
        # The ring flip stream, built and decoded; the HAL submits it.
        'src\chipsets\intel\i9xx_flip.c',
        # Streaming GTT/PTE inventory; pure arithmetic, no MMIO access here.
        'src\chipsets\intel\i9xx_gtt.c',
        # Phase 4 sandbox/ring arithmetic and exact command allowlist.
        'src\chipsets\intel\i9xx_ring.c',
        # DirectDraw 2D blit builders and allowlist; the HAL submits them.
        'src\chipsets\intel\i9xx_blt.c',
        # GDI screen-to-screen copies: bands and stream; gdi_gen3.c submits.
        'src\chipsets\intel\i9xx_gdi.c',
        # The hardware cursor: shape, position, registers; cursor16.c writes.
        'src\chipsets\intel\i9xx_cursor.c',
        # One-shot Phase 4 arm contract and packet CRC.
        'src\chipsets\intel\i9xx_arm.c',
        'src\chipsets\intel\i9xx_float.c',
        'src\chipsets\intel\i9xx_3d.c',
        'src\chipsets\intel\i9xx_fragprog.c',
        # General fragment-program encoder: PS 1.1 on Gen3, step 2.
        'src\chipsets\intel\i9xx_fs.c',
        # Pixel shader 1.x to the fragment program: step 3.
        'src\chipsets\intel\i9xx_ps11.c',
        # Pixel shader 2.0 to the fragment program: Gen3 PS 2.0 step G2.
        'src\chipsets\intel\i9xx_ps20.c',
        # The shader stream's constants and vertex run: step 5c.
        'src\chipsets\intel\i9xx_shader.c',
        'src\chipsets\intel\i9xx_fog.c',
        'src\chipsets\intel\i9xx_multitex.c',
        'src\chipsets\intel\i9xx_vbuf.c',
        'src\chipsets\intel\i9xx_dx9.c',
        'src\chipsets\intel\i9xx_arena.c',
        'src\chipsets\intel\i9xx_vertex.c',
        'src\chipsets\intel\i9xx_3d_stream.c',
        # Phase 6 scene table and per-scene stream assembly.
        'src\chipsets\intel\i9xx_scene.c',
        'src\chipsets\intel\i9xx_texture.c',
        'src\chipsets\intel\i9xx_3d_decode.c',
        'src\chipsets\intel\i9xx_chain.c',
        # Pure rasterizer arithmetic: no DDHAL, MMIO or assembly dependencies.
        'src\display32\d3d\d3d_raster.c',
        'src\display32\d3d\d3d_soft_queue.c',
        # The software renderer's batch counts (measurement builds only).
        'src\common\soft_census.c',
        # Back-face culling decision; the core applies it, no DDHAL here.
        # The neutral render core: screen-space clipping, the list builder
        # and the cull decision, shared by the D3D core and the OpenGL ICD.
        'src\display32\r3d\r3d_clip.c',
        'src\display32\r3d\r3d_records.c',
        'src\display32\r3d\r3d_cull.c',
        'src\display32\r3d\r3d_line.c',
        'src\display32\r3d\r3d_clear.c',
        'src\display32\r3d\r3d_validate.c',
        # Fixed-function T&L: the key rule, and the reference evaluator
        # (docs\plans\hardware-tnl.md, step 2; in the HAL too since
        # 2026-12-18, for d3d_tnl_cpu.c).
        'src\display32\r3d\r3d_tnl.c',
        'src\display32\r3d\r3d_tnl_ref.c',
        # Direct3D 8 vertex shaders 1.x: parser and interpreter.
        'src\display32\r3d\r3d_vs11.c',
        'src\display32\r3d\r3d_vs20.c',
        'src\opengl\gl_state.c',
        'src\opengl\gl_matrix.c',
        'src\opengl\gl_prim.c',
        'src\opengl\gl_texture.c',
        'src\opengl\gl_get.c',
        'src\opengl\gl_pixels.c',
        'src\opengl\gl_varray.c',
        'src\opengl\gl_attrib.c',
        'src\opengl\gl_light.c',
        'src\opengl\gl_texgen.c',
        'src\opengl\gl_combine.c',
        'src\opengl\gl_dlist.c',
        # GLIDE2X.DLL's pure logic (docs\plans\glide-2x-wrapper.md, Phase 1).
        'src\glide\glide_vertex.c',
        'src\glide\glide_texmem.c',
        'src\glide\glide_texfmt.c',
        'src\glide\glide_state.c',
        'src\common\startup_logo.c',
        # GLIDE3X.DLL's pure logic (docs\plans\glide-3x-wrapper.md, Phase 1).
        'src\glide3\glide3_layout.c',
        # ATI3DCIF.DLL's pure logic (docs\plans\ati-3dcif-wrapper.md, Phase 2).
        'src\cif\cif_vertex.c',
        'src\cif\cif_state.c',
        'src\cif\cif_texfmt.c',
        # Direct3D render state to the neutral draw: the identity, asserted.
        'src\display32\d3d\d3d_state.c',
        'tests\host\test_d3d_state.c',
        'src\display32\d3d\d3d_share_heap.c',
        'tests\host\test_d3d_share_heap.c',
        # Table fog as a per-vertex factor in the specular alpha.
        'src\display32\d3d\d3d_fog.c',
        'tests\host\test_d3d_fog.c',
        # The DrawPrimitives2 command walker: record layouts and bounds.
        'src\display32\d3d\d3d_dp2.c',
        'tests\host\test_d3d_dp2.c',
        # Its DirectX 8 records and stream draws.
        'tests\host\test_d3d_dp2_dx8.c',
        # And its DirectX 9 records.
        'tests\host\test_d3d_dp2_dx9.c',
        # DDI 8's D3DCAPS8 and format list from the DDI 7 description.
        'src\display32\d3d\d3d_caps8.c',
        'tests\host\test_d3d_caps8.c',
        # DDI 9's D3DCAPS9 from D3DCAPS8.
        'src\display32\d3d\d3d_caps9.c',
        'tests\host\test_d3d_caps9.c',
        # Shader tokens 1.0-3.0, vertex and pixel, into one list (the
        # DirectX 9 shader core, docs\plans\directx9c-shader-model-3.md).
        'src\display32\d3d\d3d_shader9.c',
        'tests\host\test_d3d_shader9.c',
        # Its interpreter's maths, without a C runtime.
        'src\display32\d3d\d3d_sm_math.c',
        'tests\host\test_d3d_sm_math.c',
        # And the interpreter itself, the core's reference.
        'src\display32\d3d\d3d_shader9_ref.c',
        'tests\host\test_d3d_shader9_ref.c',
        # The vertex shader reference, vs_1_1, the GCN VS translator's.
        'src\display32\d3d\d3d_shader9_vs_ref.c',
        'tests\host\test_d3d_shader9_vs_ref.c',
        # vs_2_0's static flow control unrolled for the GCN translator.
        'src\display32\d3d\d3d_shader9_vsflat.c',
        # Pixel shader 1.0/1.1: the parser, and the host-only reference
        # interpreter the Haswell translator is held to.
        'src\display32\d3d\d3d_ps11.c',
        'src\display32\d3d\d3d_ps11_ref.c',
        'tests\host\test_d3d_ps11.c',
        # The core's pixel shader state: table, constants, stages, vertex.
        'src\display32\d3d\d3d_ps.c',
        'tests\host\test_d3d_ps.c',
        # PS 2.0's core state (directx9c-shader-model-3.md step 4a).
        'src\display32\d3d\d3d_ps9.c',
        'tests\host\test_d3d_ps9.c',
        # DDI 7's CreateSurfaceEx handle table.
        'src\display32\d3d\d3d_handles.c',
        'tests\host\test_d3d_handles.c',
        # The HAL's texture records, placed by surface.
        'src\display32\d3d\d3d_texslot.c',
        'tests\host\test_d3d_texslot.c',
        # DDI 7's state blocks (D3DDP2OP_STATESET).
        'src\display32\d3d\d3d_sblock.c',
        'tests\host\test_d3d_sblock.c',
        # The vm family's interface choice (vm_policy.c is a Backend source).
        'tests\host\test_vm.c',
        # The SVGA3D command words (docs\plans\vm-family.md, Phase 5a).
        'src\chipsets\vm\svga3d_cmd.c',
        'src\chipsets\vm\svga3d_pool.c',
        'tests\host\test_svga3d_cmd.c',
        # The neutral draw to SVGA3D states.
        'src\display32\d3d\d3d_svga_map.c',
        'tests\host\test_d3d_svga_map.c',
        # Pixel shaders as the Direct3D 9 tokens SVGA3D takes.
        'src\display32\d3d\d3d_svga_ps.c',
        'src\display32\d3d\d3d_svga_ps9.c',
        'tests\host\test_d3d_svga_ps.c',
        # The Direct3D 7 T&L device's front end.
        'src\display32\d3d\d3d_tnl.c',
        'src\display32\d3d\d3d_tnl_cpu.c',
        'tests\host\test_d3d_tnl.c',
        # Hardware vertex processing's chip-neutral front end.
        'src\display32\d3d\d3d_vp.c',
        'src\display32\d3d\d3d_cut.c',
        'tests\host\test_d3d_cut.c',
        # DirectX 9's vertex shader functions as kept for pairing.
        'src\display32\d3d\d3d_vs9_funcs.c',
        'tests\host\test_d3d_vs9_funcs.c',
        'src\display32\d3d\d3d_query.c',
        'tests\host\test_d3d_query.c',
        # StretchRect's linear filter.
        'src\display32\d3d\d3d_stretch.c',
        'tests\host\test_d3d_stretch.c',
        'tests\host\test_d3d_vp.c',
        # The resident buffer pool: blocks, renames, stamps.
        'src\display32\d3d\d3d_vbpool.c',
        'tests\host\test_d3d_vbpool.c',
        # GCN vertex fetch: declaration types to buffer resource words.
        'src\chipsets\ati\vi\vi_fetch.c',
        'tests\host\test_vi_fetch.c',
        # The GCN fetch vertex shader, run in the GCN model against the
        # CPU's wide vertex.
        'src\chipsets\ati\vi\vi_vsfetch.c',
        'tests\host\test_vi_vsfetch.c',
        # The vs_1_1 translator, held to the vertex reference.
        'src\chipsets\ati\vi\vi_vs.c',
        'tests\host\test_vi_vs.c',
        # Fixed function as a vs_1_1 program, held to the T&L reference.
        'src\display32\d3d\d3d_ffvs.c',
        'tests\host\test_d3d_ffvs.c',
        # Which D3D engine serves the chip, at publish time and every call.
        'src\display32\d3d\d3d_select.c',
        'tests\host\test_d3d_select.c',
        # The neutral draw to the Mach64 policy request and draw state.
        'src\display32\d3d\d3d_mach64_map.c',
        'tests\host\test_d3d_mach64_map.c',
        # The neutral draw to SiS 6326 state, texture and triangle words.
        'src\display32\d3d\d3d_sis6326_map.c',
        'tests\host\test_d3d_sis6326_map.c',
        # The neutral draw to VSA-100 3D builder state and vertices.
        'src\display32\d3d\d3d_tdfx_map.c',
        'tests\host\test_d3d_tdfx_map.c',
        # The neutral draw to Rage 128 3D builder state.
        'src\display32\d3d\d3d_r128_map.c',
        'src\display32\d3d\d3d_eg_map.c',
        'src\display32\d3d\d3d_vi_map.c',
        'tests\host\test_d3d_r128_map.c',
        'tests\host\test_d3d_eg_map.c',
        'tests\host\test_d3d_vi_map.c',
        # The neutral draw to GT218 Tesla 3D state.
        'src\display32\d3d\d3d_nv50_map.c',
        'tests\host\test_d3d_nv50_map.c',
        'src\display32\d3d\d3d_ga102_map.c',
        'tests\host\test_d3d_ga102_map.c',
        # The neutral draw to R6xx (HD 2600 XT) 3D builder state.
        'src\display32\d3d\d3d_r6_map.c',
        'tests\host\test_d3d_r6_map.c',
        # The neutral draw to RS690 3D builder state.
        'src\display32\d3d\d3d_rs690_map.c',
        'tests\host\test_d3d_rs690_map.c',
        # The neutral draw to RV280 (Radeon 9250, R200) 3D builder state.
        'src\display32\d3d\d3d_rv280_map.c',
        'tests\host\test_d3d_rv280_map.c',
        # The neutral draw to NV34 (GeForce FX 5200) 3D builder state.
        'src\display32\d3d\d3d_nv34_map.c',
        'tests\host\test_d3d_nv34_map.c',
        'src\display32\d3d\d3d_hsw_map.c',
        'tests\host\test_d3d_hsw_map.c',
        'src\display32\d3d\d3d_mga_map.c',
        'tests\host\test_d3d_mga_map.c',
        'src\display32\d3d\d3d_i9xx_target.c',
        'src\display32\d3d\d3d_i9xx_dx9.c'
    ) + $backendSourceNames + @(
        'src\display16\display_component.c',
        'src\minivdd32\minivdd_component.c',
        'tests\host\test_family_matrix.c',
        'tests\host\test_hw16_modes.c',
        'tests\host\test_vbe_parse.c',
        'tests\host\test_vbe_modes.c',
        'tests\host\test_vbe_cache.c',
        'tests\host\test_edid.c',
        'tests\host\test_display_audio.c',
        'tests\host\test_dcn21_audio.c',
        'tests\host\test_psp12.c',
        'tests\host\test_gfxhub9.c',
        'tests\host\test_sdma41.c',
        'tests\host\test_gfx9_cp.c',
        'tests\host\test_dcn21_scanout.c',
        'tests\host\test_dcn21_palette.c',
        'tests\host\test_dce_cursor.c',
        'tests\host\test_cezanne_palette.c',
        'tests\host\test_dcn21_overlay.c',
        'tests\host\test_gfx9_zorder.c',
        'tests\host\test_gfx9_standard.c',
        'tests\host\test_atom_ddc.c',
        'tests\host\test_vbios_panel.c',
        'tests\host\test_atom_vesa.c',
        'tests\host\test_image_fit.c',
        'tests\host\test_mtrr.c',
        'tests\host\test_pat.c',
        'tests\host\test_heap_alias.c',
        'tests\host\test_shadow.c',
        'tests\host\test_convert16.c',
        'tests\host\test_flip_cursor.c',
        'tests\host\test_window_fit.c',
        'tests\host\test_vram_probe.c',
        'tests\host\test_update_proto.c',
        'tests\host\test_crypto.c',
        'tests\host\test_update_release.c',
        'tests\host\test_inflate.c',
        'tests\host\test_update_inf.c',
        'tests\host\test_d3dmode.c',
        'tests\host\test_vsync.c',
        'tests\host\test_mode_trap.c',
        'tests\host\test_native_size.c',
        'tests\host\test_texfmt.c',
        'tests\host\test_avivo_lut.c',
        'tests\host\test_vbe_crtc.c',
        'tests\host\test_d3d_raster.c',
        'tests\host\test_d3d_soft_queue.c',
        'tests\host\test_soft_census.c',
        'tests\host\test_r3d_clip.c',
        'tests\host\test_r3d_cull.c',
        'tests\host\test_r3d_line.c',
        'tests\host\test_r3d_clear.c',
        'tests\host\test_r3d_runs.c',
        'tests\host\test_r3d_records.c',
        'tests\host\test_r3d_validate.c',
        'tests\host\test_r3d_tnl.c',
        'tests\host\test_gl_state.c',
        'tests\host\test_gl_matrix.c',
        'tests\host\test_gl_prim.c',
        'tests\host\test_gl_texture.c',
        'tests\host\test_gl_get.c',
        'tests\host\test_gl_pixels.c',
        'tests\host\test_gl_varray.c',
        'tests\host\test_gl_attrib.c',
        'tests\host\test_gl_light.c',
        'tests\host\test_gl_texgen.c',
        'tests\host\test_gl_combine.c',
        'tests\host\test_gl_dlist.c',
        'tests\host\test_glide_vertex.c',
        'tests\host\test_glide_texture.c',
        'tests\host\test_glide_state.c',
        'tests\host\test_startup_logo.c',
        'tests\host\test_glide3_layout.c',
        'tests\host\test_cif_vertex.c',
        'tests\host\test_cif_state.c',
        'tests\host\test_cif_texture.c',
        'tests\host\test_donewait.c',
        'tests\host\test_stallwait.c',
        'tests\host\test_drawnote.c',
        'tests\host\test_trace_fold.c',
        'tests\host\test_diag_log.c',
        'tests\host\test_diag_identity.c',
        'tests\host\test_i9xx_cover.c',
        'tests\host\test_i9xx_depth.c',
        'tests\host\test_i9xx_wm.c',
        'tests\host\test_surface_range.c',
        'tests\host\test_i9xx_pool.c',
        'tests\host\test_i9xx_vbuf.c',
        'tests\host\test_i9xx_dx9.c',
        'tests\host\test_frame_grab.c',
        'tests\host\test_blt_key.c',
        'tests\host\test_blt_mask.c',
        'tests\host\test_blt_present.c',
        'tests\host\test_i9xx_mmio.c',
        'tests\host\test_i9xx_gtt.c',
        'tests\host\test_intel_hsw.c',
        'tests\host\test_intel_hsw_eu.c',
        'tests\host\hsw_eu_sim.c',
        'tests\host\test_intel_hsw_vs.c',
        'tests\host\test_intel_hsw_vs11.c',
        'tests\host\test_intel_hsw_ps11.c',
        'tests\host\test_intel_hsw_ps20.c',
        'tests\host\test_intel_hsw_3d.c',
        'tests\host\test_intel_snb_3d.c',
        'tests\host\test_intel_hsw_pipe.c',
        'tests\host\test_intel_hsw_fetch.c',
        'tests\host\test_intel_hsw_display.c',
        'tests\host\test_panel_controls.c',
        'tests\host\test_intel_g4.c',
        'tests\host\test_i9xx_ring.c',
        'tests\host\test_i9xx_blt.c',
        'tests\host\test_i9xx_gdi.c',
        'tests\host\test_i9xx_cursor.c',
        'tests\host\test_i9xx_arm.c',
        'tests\host\test_i9xx_3d.c',
        'tests\host\test_i9xx_fs.c',
        'tests\host\i9xx_fs_sim.c',
        'tests\host\test_i9xx_ps11.c',
        'tests\host\test_i9xx_ps20.c',
        'tests\host\test_i9xx_shader.c',
        'tests\host\test_mach64_engine.c',
        'tests\host\test_mach64_policy.c',
        'tests\host\test_mach64_draw.c',
        'tests\host\test_mach64_crtc.c',
        'tests\host\test_r128_crtc.c',
        'tests\host\test_rv280_crtc.c',
        'tests\host\test_rv280_3d.c',
        'tests\host\test_r128_ring.c',
        'tests\host\test_rage2_trap.c',
        'tests\host\rage2_reference.c',
        'tests\host\test_rage2_setup.c',
        'tests\host\test_rage2_draw.c',
        'tests\host\test_sis6326_engine.c',
        'tests\host\test_sis6326_3d.c',
        'tests\host\test_mga_engine.c',
        'tests\host\test_mga_bars.c',
        'tests\host\test_mga_3d.c',
        'tests\host\test_mga_setup.c',
        'tests\host\test_vsa100_decode.c',
        'tests\host\test_tdfx_2d.c',
        'tests\host\test_tdfx_hwc.c',
        'tests\host\test_tdfx_3d.c',
        'tests\host\test_nv3_2d.c',
        'tests\host\test_nv34_2d.c',
        'tests\host\test_nv34_3d.c',
        'tests\host\test_nv3_3d.c',
        'tests\host\test_nv50_grctx.c',
        'tests\host\test_nv50_chan.c',
        'tests\host\test_gf108_chan.c',
        'tests\host\test_gf108_gr.c',
        'tests\host\gf108_sh_sim.c',
        'tests\host\test_gf108_d3d.c',
        'tests\host\test_gf108_ps11.c',
        'tests\host\test_ga102_chan.c',
        'tests\host\ga102_sh_sim.c',
        'tests\host\test_ga102_shader.c',
        'tests\host\test_ga102_3d.c',
        'tests\host\test_ga102_d3d.c',
        'tests\host\test_ga102_ps11.c',
        'tests\host\test_ga102_files.c',
        'tests\host\test_ga102_gr.c',
        'tests\host\test_ga102_start.c',
        'tests\host\test_nv50_init.c',
        'tests\host\test_nv50_clk.c',
        'tests\host\test_nv50_3d.c',
        'tests\host\test_nv50_shader.c',
        'tests\host\nv50_sh_sim.c',
        'tests\host\test_nv50_ps11.c',
        'tests\host\test_nv50_d3d.c',
        'tests\host\test_r128_2d.c',
        'tests\host\test_r128_3d.c',
        'tests\host\test_rs690_2d.c',
        'tests\host\test_rs690_3d.c',
        'tests\host\test_rs690_ring.c',
        'tests\host\test_r500_fp.c',
        'tests\host\test_rv515_3d.c',
        'tests\host\test_eg_dma.c',
        'tests\host\test_r6_dma.c',
        'tests\host\test_r6_3d.c',
        'tests\host\test_eg_shader.c',
        # The TeraScale shader core model and its tests.
        'tests\host\ts_sim.c',
        'tests\host\test_ts_sim.c',
        'tests\host\test_ts_ps11.c',
        'tests\host\test_ts_ps20.c',
        'tests\host\test_ts_vs.c',
        'tests\host\test_ga102_ps20.c',
        'tests\host\test_gf108_ps20.c',
        'tests\host\gf108_tight.c',
        'tests\host\test_gf108_tight.c',
        'tests\host\test_ga102_vs.c',
        'tests\host\test_gf108_vs.c',
        'tests\host\test_gf108_clk.c',
        # DirectX 8's vertex shaders as DirectX 9's, by the same test.
        'src\display32\d3d\d3d_vs11_sm.c',
        'tests\host\test_eg_3d.c',
        # V9XEG3D /ps11's draws, run in the model before a card.
        'tests\host\test_eg_ps11_draw.c',
        'tests\host\test_cm_shader.c',
        'tests\host\test_cm_3d.c',
        'tests\host\test_vi_sdma.c',
        'tests\host\test_carrizo_sclk.c',
        'tests\host\test_si_dma.c',
        'tests\host\test_atombios.c',
        'tests\host\test_si_gpu.c',
        'tests\host\test_cik_shader.c',
        'tests\host\test_cik_gpu.c',
        'tests\host\test_vi_3d.c',
        'tests\host\gcn_sim.c',
        'tests\host\test_gcn_sim.c',
        'tests\host\test_vi_ps11.c',
        'tests\host\test_vi_ps20.c',
        # Its PS 1.1 corpus through the DirectX 9 core, compared.
        'tests\host\test_d3d_shader9_ps11.c',
        'tests\host\test_main.c'
    )

    if ($Compiler -eq 'Watcom') {
        # Tests the actual #pragma aux fistp converter shipped in the HAL.
        # test_main.c gates this group on __WATCOMC__ and reports the MSVC skip.
        $sourceNames += @(
            'src\display32\d3d\d3d_zfixed.c',
            'tests\host\test_d3d_zfixed.c'
        )
    }
    return $sourceNames
}
