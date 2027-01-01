[CmdletBinding()]
param(
    [string]$BuildId
)

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent $PSScriptRoot
$outputDir = Join-Path $repoRoot "build\ddraw-hal"
$imageBase = [uint32]::Parse("B0400000",
    [System.Globalization.NumberStyles]::HexNumber)

. (Join-Path $PSScriptRoot "common.ps1")
if (-not $BuildId) {
    $BuildId = Get-V9xBuildId -RepoRoot $repoRoot -Fallback "ddraw-hal-local"
}
if ($BuildId -notmatch '^[A-Za-z0-9._+-]+$') {
    throw "BuildId may contain only letters, digits, dot, underscore, plus, and hyphen."
}

$watcomRoot = $env:WATCOM
if (-not $watcomRoot -and (Test-Path -LiteralPath "C:\WATCOM")) {
    $watcomRoot = "C:\WATCOM"
}
if (-not $watcomRoot) {
    throw "Open Watcom was not found. Set WATCOM or install it at C:\WATCOM."
}

$compiler = Join-Path $watcomRoot "binnt64\wcc386.exe"
$linker = Join-Path $watcomRoot "binnt64\wlink.exe"
$dumper = Join-Path $watcomRoot "binnt64\wdump.exe"
$disassembler = Join-Path $watcomRoot "binnt64\wdis.exe"
$kernel32 = Join-Path $watcomRoot "lib386\nt\kernel32.lib"
$missingInputs = @(@($compiler, $linker, $dumper, $disassembler, $kernel32) |
    Where-Object { -not (Test-Path -LiteralPath $_) })
if ($missingInputs.Count -ne 0) {
    throw "Required DirectDraw HAL inputs are missing: $($missingInputs -join ', ')"
}

$env:WATCOM = $watcomRoot
$env:Path = "$(Join-Path $watcomRoot 'binnt64');$(Join-Path $watcomRoot 'binnt');$env:Path"
$env:INCLUDE = "$(Join-Path $watcomRoot 'h');$(Join-Path $watcomRoot 'h\nt')"
New-Item -ItemType Directory -Force -Path $outputDir | Out-Null

$includeDir = Join-Path $repoRoot "include"
# The HAL's own private header lives beside its sources, so every translation
# unit can say #include "ddhal_internal.h" regardless of which subdirectory it
# sits in.
$privateIncludeDir = Join-Path $repoRoot "src\display32"
# One entry per translation unit. Object names are flattened into one output
# directory, so two sources may not share a base name.
$sources = @(
    # Policy the engine asks rather than decides: whether an idle wait should
    # keep spinning for a 3D-done bit the part may not have. Pure, and
    # host-tested in tests\host\test_donewait.c.
    "src\common\donewait.c",
    # Which part of DirectDraw's own mapping of the frame buffer to
    # write-combine, and when to ask. Pure, and host-tested in
    # tests\host\test_heap_alias.c.
    "src\common\heap_alias.c",
    # When a wait for the GPU has stalled rather than run long. Pure, and
    # host-tested in tests\host\test_stallwait.c.
    "src\common\stallwait.c",
    # Policy the present trace asks rather than decides: whether a batch
    # is the frame's first draw to record, which turns on a submission
    # having happened and not on a return value. Pure, and host-tested in
    # tests\host\test_drawnote.c.
    "src\common\drawnote.c",
    # Whether a trace ring event is appended or counted on the entry
    # already there: pure, and host-tested in tests\host\test_trace_fold.c.
    "src\common\trace_fold.c",
    # When V9XD7.LOG and V9XPS.LOG roll over to .OLD: pure, and
    # host-tested in tests\host\test_diag_log.c.
    "src\common\diag_log.c",
    # The trace snapshot's process table and text copies: pure, and
    # host-tested in tests\host\test_diag_identity.c.
    "src\common\diag_identity.c",
    # The Gen3 display FIFO watermark, as arithmetic: pure, and
    # host-tested in tests\host\test_i9xx_wm.c because the
    # machine it describes has no network.
    "src\common\i9xx_cover.c",
    "src\common\i9xx_depth.c",
    "src\common\i9xx_wm.c",
    # A render target's footprint against stolen memory and the texture
    # pool: pure, and host-tested in tests\host\test_surface_range.c.
    "src\common\surface_range.c",
    # The flip-path frame grab's arithmetic: pure, and host-tested in
    # tests\host\test_frame_grab.c.
    "src\common\frame_grab.c",
    # The source colour-keyed copy behind DDBLT_KEYSRC: pure, and
    # host-tested in tests\host\test_blt_key.c.
    "src\common\blt_key.c",
    # Masked 32-bit fills, depth- or stencil-only clears of a D24S8 cell:
    # pure, and host-tested in tests\host\test_blt_mask.c.
    "src\common\blt_mask.c",
    # Which copies the Blt callback takes, a window's frames among them;
    # pure, and host-tested in tests\host\test_blt_present.c.
    "src\common\blt_present.c",
    # PE32 export-by-ordinal walk, as arithmetic over a bounded byte range:
    # pure, and host-tested in tests\host\test_pe_export.c. The HAL uses it
    # to reach KERNEL32's Win16-mutex ordinals, which GetProcAddress refuses.
    "src\common\pe_export.c",
    # PE32 import-slot walk, same terms (tests\host\test_pe_import.c): which
    # of the program's import slots the process watch replaces.
    "src\common\pe_import.c",
    # The [Velocity9x] VSync rule the flip path asks per flip: pure, and
    # host-tested in tests\host\test_vsync.c.
    "src\common\vsync.c",
    # Which 32-bit texture layouts CanCreateSurface refuses: pure, and
    # host-tested in tests\host\test_texfmt.c.
    "src\common\texfmt.c",
    # The screen shadow's rectangle arithmetic: the HAL marks what an engine
    # copy left stale (tests\host\test_shadow.c).
    "src\common\shadow.c",
    # A 16 bpp page converted to a 32 bpp screen, for a card whose BIOS
    # has no 16 bpp mode (tests\host\test_convert16.c).
    "src\common\convert16.c",
    # GDI's cursor drawn into the pages a full-screen program flips
    # (tests\host\test_flip_cursor.c).
    "src\common\flip_cursor.c",
    # A Direct3D 9 window left with its frame's inside
    # (tests\host\test_window_fit.c), and the part that asks Windows.
    "src\common\window_fit.c",
    "src\display32\ddhal_window.c",
    "src\common\startup_logo.c",
    "src\display32\ddhal_core.c",
    # The Win16 mutex measurement: resolves _ConfirmWin16Lock through the
    # walk above and counts its answer at six callback entry points.
    "src\display32\win16lock.c",
    # How each program using the HAL ends: exit, message box, fault filter.
    "src\display32\ddhal_watch.c",
    # DirectDraw's own mapping of the frame buffer, write-combined.
    "src\display32\ddhal_alias.c",
    # DirectDraw overlays, on the Cezanne's DCN 2.1 pipe 1 alone.
    "src\display32\ddhal_overlay.c",
    "src\display32\blt_cpu.c",
    "src\display32\engines\vga_scanout.c",
    # The vm family's DISPI flips, and the policy that places them.
    "src\display32\engines\vm_scanout.c",
    "src\chipsets\vm\vm_policy.c",
    # VMware's SVGA3D: the command words and the pages of guest RAM, the
    # FIFO and object tables, the neutral draw to states, and the engine.
    "src\chipsets\vm\svga3d_cmd.c",
    "src\chipsets\vm\svga3d_pool.c",
    "src\display32\engines\eng_svga.c",
    "src\display32\d3d\d3d_svga_map.c",
    "src\display32\d3d\d3d_svga_ps.c",
    "src\display32\d3d\d3d_svga_ps9.c",
    "src\display32\d3d\d3d_svga.c",
    # The Intel pipe controls and the dispatch between them and the VGA ones.
    "src\display32\engines\i9xx_scanout.c",
    "src\display32\engines\eng_s3_virge.c",
    "src\display32\engines\eng_s3_trio.c",
    # The Gen3 blitter: DirectDraw fills and copies through the ring.
    "src\display32\engines\eng_i9xx.c",
    # Phase 1 Mach64 status/wait/recovery wrapper; manifests still publish NONE.
    "src\display32\engines\eng_mach64.c",
    "src\display32\engines\m64_scanout.c",
    "src\display32\engines\r128_scanout.c",
    "src\display32\engines\eg_scanout.c",
    "src\display32\engines\r128_cce.c",
    "src\chipsets\ati\rage128\r128_crtc.c",
    "src\chipsets\ati\rage128\r128_ring.c",
    "src\chipsets\ati\mach64_engine.c",
    "src\chipsets\ati\mach64_policy.c",
    "src\chipsets\ati\mach64_draw.c",
    # The Rage II class: CPU triangle setup, the trapezoid and state
    # builders, and the draw policy and packets, all host-tested.
    "src\chipsets\ati\mach64_crtc.c",
    "src\chipsets\ati\rage2_trap.c",
    "src\chipsets\ati\rage2_setup.c",
    "src\chipsets\ati\rage2_draw.c",
    # The SiS 6326 2D engine: fill and copy through the host-tested builder.
    "src\display32\engines\eng_sis6326.c",
    "src\chipsets\sis\sis6326_engine.c",
    # The MGA-2064W drawing engine: fill and copy through the host-tested
    # builder.
    "src\display32\engines\eng_mga.c",
    "src\chipsets\matrox\mga_engine.c",
    # The VSA-100 2D engine: fill and copy through the host-tested builder.
    "src\display32\engines\eng_tdfx.c",
    "src\chipsets\tdfx\tdfx_2d.c",
    # The RIVA 128 2D engine: rivafb's bring-up, fill and copy through the
    # host-tested builder.
    "src\display32\engines\eng_nv3.c",
    "src\chipsets\nvidia\nv3_2d.c",
    # The GeForce FX 5200 2D engine: xf86-video-nv's NV30 bring-up, one DMA
    # channel, fill and copy through the host-tested builder.
    "src\display32\engines\eng_nv34.c",
    "src\chipsets\nvidia\nv34\nv34_2d.c",
    # Its 3D builders (Phase 4 of docs\plans\nvidia-nv34-3d.md): the
    # context image eng_nv34.c loads, and the methods d3d_nv34.c sends.
    "src\chipsets\nvidia\nv34\nv34_3d.c",
    # The GT218 2D engine: one PFIFO channel and class 502D, its
    # structures, context program and bring-up from the host-tested
    # builders.
    "src\display32\engines\eng_nv50.c",
    "src\chipsets\nvidia\gt218\nv50_chan.c",
    "src\chipsets\nvidia\gt218\nv50_2d.c",
    "src\chipsets\nvidia\gt218\nv50_grctx.c",
    "src\chipsets\nvidia\gt218\nv50_init.c",
    # The G96's core and shader reclock, run before the bring-up.
    "src\chipsets\nvidia\gt218\nv50_clk.c",
    # The GT218 3D engine on the same channel: the setup, the encoder,
    # the Direct3D programs and state, the neutral draw to them, and the
    # engine that places surfaces and submits.
    "src\chipsets\nvidia\gt218\nv50_3d.c",
    "src\chipsets\nvidia\gt218\nv50_shader.c",
    "src\chipsets\nvidia\gt218\nv50_d3d.c",
    # The GT218's pixel shader 1.x translator (draw_shader).
    "src\chipsets\nvidia\gt218\nv50_ps11.c",
    # The GT218's row blocks: where tiled Z and colour shadows may go.
    "src\chipsets\nvidia\gt218\nv50_rblock.c",
    # The GT218's display start (CR0C/CR0D/CR35/CR34), for flips.
    "src\chipsets\nvidia\gt218\nv50_crtc.c",
    # The GA102's copy engine: one channel, its structures and method
    # words from the host-tested builder.
    "src\display32\engines\eng_ga102.c",
    "src\chipsets\nvidia\ga102\ga102_chan.c",
    "src\chipsets\nvidia\ga102\ga102_fb.c",
    # The GF108's graphics engine for 2D: its start-up, register lists and
    # method words, with nouveau's microcode (licence in NOTICES.TXT).
    "src\display32\engines\eng_gf108.c",
    "src\chipsets\nvidia\gf108\gf108_chan.c",
    "src\chipsets\nvidia\gf108\gf108_gr.c",
    "src\chipsets\nvidia\gf108\gf108_gr_lists.c",
    "src\chipsets\nvidia\gf108\gf108_gr_fw.c",
    "src\chipsets\nvidia\gf108\gf108_2d.c",
    "src\chipsets\nvidia\gf108\gf108_fb.c",
    # Its Direct3D: the GA102's sources compiled again under GF108 names
    # (gf108_d3d.h), with the Fermi shader encoder.
    "src\chipsets\nvidia\gf108\gf108_shader.c",
    "src\chipsets\nvidia\gf108\gf108_3d.c",
    "src\chipsets\nvidia\gf108\gf108_d3d.c",
    "src\chipsets\nvidia\gf108\gf108_ps11.c",
    "src\chipsets\nvidia\gf108\gf108_vs.c",
    "src\chipsets\nvidia\gf108\gf108_clk.c",
    "src\display32\d3d\d3d_gf108_map.c",
    "src\display32\d3d\d3d_gf108.c",
    # The GA102's 3D start-up at the first Direct3D use, from the owner's files:
    # the policy is host-tested against a model of the card.
    "src\display32\engines\eng_ga102_3d.c",
    "src\chipsets\nvidia\ga102\ga102_start.c",
    "src\chipsets\nvidia\ga102\ga102_wpr.c",
    "src\chipsets\nvidia\ga102\ga102_files.c",
    "src\chipsets\nvidia\ga102\ga102_gr.c",
    "src\chipsets\nvidia\ga102\ga102_3d.c",
    "src\chipsets\nvidia\ga102\ga102_shader.c",
    # Its Direct3D: state, shaders and the draw, host-tested.
    "src\chipsets\nvidia\ga102\ga102_d3d.c",
    # DirectX 8 pixel shaders as its programs, host-tested.
    "src\chipsets\nvidia\ga102\ga102_ps11.c",
    "src\chipsets\nvidia\ga102\ga102_ps20.c",
    "src\display32\d3d\d3d_ga102_map.c",
    "src\display32\d3d\d3d_ga102.c",
    "src\display32\d3d\d3d_nv50_map.c",
    "src\display32\d3d\d3d_nv50.c",
    # The RS690 2D engine: fill and copy through the host-tested builder;
    # flips on its AVIVO controller D1.
    "src\display32\engines\eng_rs690.c",
    "src\display32\engines\rs690_scanout.c",
    # Its command processor: Direct3D through a ring in video memory, the
    # packets host-tested, the microcode from linux-firmware.
    "src\display32\engines\rs690_cp.c",
    "src\chipsets\ati\rs690\rs690_ring.c",
    "src\chipsets\ati\rs690\rs690_cp_microcode.c",
    # The Cezanne's DCN 2.1 flips, and their host-tested arithmetic.
    "src\display32\engines\soc15_scanout.c",
    "src\chipsets\ati\soc15\dcn21_scanout.c",
    "src\chipsets\ati\soc15\dcn21_overlay.c",
    "src\chipsets\ati\rs690\rs690_2d.c",
    # The RV280's 2D engine: the same builder, the pre-R300 flush; flips
    # on its legacy CRTC.
    "src\display32\engines\eng_rv280.c",
    "src\display32\engines\rv280_scanout.c",
    "src\chipsets\ati\rv280\rv280_crtc.c",
    # Its D3D object's words, for the bring-up and d3d_nv3.c.
    "src\chipsets\nvidia\nv3_3d.c",
    # The Rage 128 2D engine: fill and copy through the host-tested builder.
    "src\display32\engines\eng_r128.c",
    "src\chipsets\ati\rage128\r128_2d.c",
    # The Evergreen async DMA engine: fill and copy packets through the
    # host-tested builder, in a ring in VRAM.
    "src\display32\engines\eng_eg.c",
    "src\chipsets\ati\evergreen\eg_dma.c",
    # The R6xx async DMA engine: fill and copy plans through the
    # host-tested builder, in the same ring window.
    "src\display32\engines\eng_r6.c",
    "src\chipsets\ati\r600\r6_dma.c",
    # The R6xx 3D engine: the CP and its microcode (licence in
    # NOTICES.TXT), the PM4 streams and shaders, the neutral draw to them,
    # and the engine that submits them.
    "src\display32\engines\r6_cp.c",
    "src\chipsets\ati\r600\r6_cp_microcode.c",
    "src\chipsets\ati\r600\r6_3d.c",
    "src\chipsets\ati\r600\r6_shader.c",
    "src\display32\d3d\d3d_r6_map.c",
    "src\display32\d3d\d3d_r6.c",
    # The Evergreen 3D engine: the CP and its microcode (licence in
    # NOTICES.TXT), the PM4 streams and shaders, the neutral draw to them,
    # and the engine that submits them.
    "src\display32\engines\eg_cp.c",
    "src\chipsets\ati\evergreen\eg_cp_microcode.c",
    "src\chipsets\ati\evergreen\eg_3d.c",
    "src\chipsets\ati\evergreen\eg_shader.c",
    # A DirectX 8 pixel shader as a TeraScale program, and the program two
    # texture stages run (d3d_eg.c).
    "src\chipsets\ati\terascale\ts_ps11.c",
    # And DirectX 9's (docs\plans\ati-terascale-dx9.md).
    "src\chipsets\ati\terascale\ts_ps20.c",
    # Trinity's Cayman tables, streams and shader relocation.
    "src\chipsets\ati\cayman\cm_3d.c",
    "src\chipsets\ati\cayman\cm_shader.c",
    "src\display32\d3d\d3d_eg_map.c",
    "src\display32\d3d\d3d_eg.c",
    # The Carrizo SDMA engine: Evergreen's DMA plans as SDMA packets
    # through the host-tested builder, and its microcode (licence in
    # NOTICES.TXT), in a ring in the carve-out.
    "src\display32\engines\eng_vi.c",
    "src\chipsets\ati\vi\vi_sdma.c",
    "src\chipsets\ati\vi\vi_sdma_microcode.c",
    # The Cezanne SDMA engine: the same plans as SDMA 4.1 packets, after
    # the PSP loads the green sardine microcode (licence in NOTICES.TXT)
    # once a session.
    "src\display32\engines\eng_soc15.c",
    "src\chipsets\ati\soc15\sdma41.c",
    "src\chipsets\ati\soc15\psp12.c",
    "src\chipsets\ati\soc15\cezanne_microcode.c",
    # Its graphics CP's once-a-session ring test: the GFXHUB list, the
    # bring-up list and the clear-state stream boot 88 ran.
    "src\chipsets\ati\soc15\gfxhub9.c",
    "src\chipsets\ati\soc15\gfx9_cp.c",
    "src\chipsets\ati\soc15\gfx9_clear_state.c",
    # Its depth buffers' SW_4KB_Z layout (ported from addrlib).
    "src\chipsets\ati\soc15\gfx9_zorder.c",
    # Its DXT textures' SW_4KB_S layout (ported from addrlib).
    "src\chipsets\ati\soc15\gfx9_standard.c",
    # Mullins (GCN 2) runs the same engine with its own SDMA microcode.
    "src\chipsets\ati\cik\cik_sdma_microcode.c",
    # Oland (GCN 1) runs the same engine type on SI's DMA engine: the plans
    # as SI DMA packets through the host-tested builder, no microcode.
    "src\chipsets\ati\si\si_dma.c",
    # Oland's clocks: the VBIOS's own tables run by the host-tested AtomBIOS
    # interpreter, to the host-tested policy's targets.
    "src\display32\engines\si_clock_apply.c",
    "src\common\atombios.c",
    "src\chipsets\ati\si\si_clocks.c",
    # Carrizo's engine clock: SMU messages to carrizo_sclk.c's level.
    "src\display32\engines\cz_sclk_apply.c",
    "src\chipsets\ati\vi\carrizo_sclk.c",
    # Trinity's engine clock, the same way: its VBIOS's SetEngineClock to
    # tn_clocks.c's target.
    "src\display32\engines\tn_clock_apply.c",
    "src\chipsets\ati\cayman\tn_clocks.c",
    # The discrete Evergreen and Northern Islands rows' clocks and VDDC: the
    # VBIOS's SetVoltage, SetEngineClock and SetMemoryClock to eg_clocks.c's
    # targets.
    "src\display32\engines\eg_clock_apply.c",
    "src\chipsets\ati\evergreen\eg_clocks.c",
    # Turks's memory sequencer start before its memory clock is raised, and
    # the sequencer microcode (licence in NOTICES.TXT).
    "src\chipsets\ati\evergreen\eg_mc_seq.c",
    "src\chipsets\ati\evergreen\eg_mc_microcode.c",
    # The Carrizo 3D engine: the graphics CP and its microcode (licence in
    # NOTICES.TXT), gpu_init's list, the clear state, the PM4 streams and
    # shaders, the neutral draw to them, and the engine that submits them.
    "src\display32\engines\vi_cp.c",
    "src\chipsets\ati\vi\vi_gfx_microcode.c",
    "src\chipsets\ati\vi\vi_gpu_init.c",
    "src\chipsets\ati\vi\vi_gpu_init_tables.c",
    "src\chipsets\ati\vi\vi_clear_state.c",
    "src\chipsets\ati\vi\vi_3d.c",
    "src\chipsets\ati\vi\vi_shader.c",
    # GCN vertex fetch: declaration types to V# words, and the fetch VS
    # (step 3 of docs\plans\ati-gcn-hardware-vertex-processing.md).
    "src\chipsets\ati\vi\vi_fetch.c",
    "src\chipsets\ati\vi\vi_vsfetch.c",
    "src\chipsets\ati\vi\vi_vs.c",
    "src\chipsets\ati\vi\vi_ps11.c",
    "src\display32\d3d\d3d_vi_map.c",
    "src\display32\d3d\d3d_vi.c",
    # Mullins (GCN 2) on the same engine: its graphics microcode (licence
    # in NOTICES.TXT), gpu_init's list, the CI clear state and start of
    # stream, and the GCN 3 to GCN 2 shader rewrite.
    "src\chipsets\ati\cik\cik_gfx_microcode.c",
    "src\chipsets\ati\cik\cik_gpu_init.c",
    "src\chipsets\ati\cik\cik_gpu_init_tables.c",
    "src\chipsets\ati\cik\cik_clear_state.c",
    "src\chipsets\ati\cik\cik_3d.c",
    "src\chipsets\ati\cik\cik_shader.c",
    # Oland (GCN 1) on the same engine: its graphics microcode (licence in
    # NOTICES.TXT), gpu_init's list, the SI clear state and start of
    # stream, and the MUBUF TL vertex shader.
    "src\chipsets\ati\si\si_gfx_microcode.c",
    "src\chipsets\ati\si\si_gpu_init.c",
    "src\chipsets\ati\si\si_gpu_init_tables.c",
    "src\chipsets\ati\si\si_clear_state.c",
    "src\chipsets\ati\si\si_3d.c",
    "src\chipsets\ati\si\si_shader.c",
    # The Haswell blitter: fill and copy on the BCS ring through the
    # host-tested builders.
    "src\display32\engines\eng_hsw.c",
    "src\chipsets\intel\hsw_3d.c",
    "src\chipsets\intel\hsw_blt_pack.c",
    # Sandy Bridge's Gen6 3D builders beside them (intel_snb_3d.h).
    "src\chipsets\intel\snb_3d.c",
    "src\chipsets\intel\hsw_eu.c",
    # Vertex kernels generated from a T&L key (hardware T&L, step 4).
    "src\chipsets\intel\hsw_vs.c",
    "src\chipsets\intel\hsw_vs11.c",
    # Pipelined render submission's slots, sequences and kernel signatures.
    "src\chipsets\intel\hsw_pipe.c",
    # DirectX 9 vertices read from the runtime's layout, the engine arena.
    "src\chipsets\intel\hsw_fetch.c",
    # i915's Gen7 render workarounds, written before the initialising batch.
    "src\chipsets\intel\hsw_wa.c",
    # Its plane-A flips: mechanics, then the host-tested arithmetic.
    "src\display32\engines\hsw_scanout.c",
    "src\chipsets\intel\hsw_display.c",
    # The GM965's Gen4 3D builders and EU kernels, host-tested.
    "src\chipsets\intel\g4_3d.c",
    "src\chipsets\intel\g4_eu.c",
    # The D3D core before its engines, matching the 2D order above: the core
    # owns the entry points and the engine selector, an engine owns registers.
    "src\display32\d3d\d3d_core.c",
    # The core's back-face culling decision, a leaf for the host build.
    # The neutral render core (Phase 1a of the OpenGL plan): the clipper,
    # list builder and cull decision the D3D core hands its triangles to.
    "src\display32\r3d\r3d_clip.c",
    "src\display32\r3d\r3d_records.c",
    "src\display32\r3d\r3d_cull.c",
    "src\display32\r3d\r3d_line.c",
    "src\display32\r3d\r3d_clear.c",
    "src\display32\r3d\r3d_validate.c",
    # The T&L key rule (docs\plans\hardware-tnl.md); host-tested in
    # tests\host\test_r3d_tnl.c.
    "src\display32\r3d\r3d_tnl.c",
    # Direct3D render state to the neutral draw description; pure and
    # host-tested in tests\host\test_d3d_state.c.
    "src\display32\d3d\d3d_state.c",
    # Table fog as a per-vertex factor; pure and host-tested in
    # tests\host\test_d3d_fog.c.
    "src\display32\d3d\d3d_fog.c",
    # The DrawPrimitives2 command walker; pure and host-tested in
    # tests\host\test_d3d_dp2.c.
    "src\display32\d3d\d3d_dp2.c",
    # DDI 8's cap words and format list, tests\host\test_d3d_caps8.c.
    "src\display32\d3d\d3d_caps8.c",
    # DDI 9's D3DCAPS9 tail, tests\host\test_d3d_caps9.c.
    "src\display32\d3d\d3d_caps9.c",
    # Pixel shaders, step 5b: the parser, the core's shader state
    # (tests\host\test_d3d_ps.c) and the Haswell translator.
    "src\display32\d3d\d3d_ps11.c",
    "src\display32\d3d\d3d_ps.c",
    "src\chipsets\intel\hsw_ps11.c",
    "src\chipsets\intel\hsw_ps20.c",
    # Pixel shader 2.0 (docs\plans\directx9c-shader-model-3.md step 4b):
    # the token parser (tests\host\test_d3d_shader9.c) and the core's PS
    # 2.0 state (tests\host\test_d3d_ps9.c).
    "src\display32\d3d\d3d_shader9.c",
    # vs_2_0's static flow control unrolled for the GCN vertex shader
    # translator (tests\host\test_d3d_shader9_vs_ref.c).
    "src\display32\d3d\d3d_shader9_vsflat.c",
    "src\display32\d3d\d3d_ps9.c",
    # And its GCN lowering (tests\host\test_vi_ps20.c), step 4c.
    "src\chipsets\ati\vi\vi_ps20.c",
    # DDI 7's CreateSurfaceEx handle table; pure and host-tested in
    # tests\host\test_d3d_handles.c.
    "src\display32\d3d\d3d_handles.c",
    # Where a texture record goes, so DestroySurface finds it at once; pure
    # and host-tested in tests\host\test_d3d_texslot.c.
    "src\display32\d3d\d3d_texslot.c",
    # DDI 7's state blocks; pure and host-tested in
    # tests\host\test_d3d_sblock.c.
    "src\display32\d3d\d3d_sblock.c",
    # The Direct3D 7 T&L device's front end; pure and host-tested in
    # tests\host\test_d3d_tnl.c.
    "src\display32\d3d\d3d_tnl.c",
    # Hardware vertex processing's streams and declarations, kept per DDI 9
    # context; pure and host-tested in tests\host\test_d3d_vp.c.
    "src\display32\d3d\d3d_vp.c",
    # The depth cut for draws read in place; tests\host\test_d3d_cut.c.
    "src\display32\d3d\d3d_cut.c",
    # DirectX 9's vertex shader functions; tests\host\test_d3d_vs9_funcs.c.
    "src\display32\d3d\d3d_vs9_funcs.c",
    # Direct3D 9's queries; tests\host\test_d3d_query.c.
    "src\display32\d3d\d3d_query.c",
    # StretchRect's linear filter; tests\host\test_d3d_stretch.c.
    "src\display32\d3d\d3d_stretch.c",
    "src\display32\d3d\d3d_ffvs.c",
    "src\display32\d3d\d3d_vs11_sm.c",
    # Resident vertex and index buffers: the pool (pure, host-tested in
    # tests\host\test_d3d_vbpool.c) and the execute-buffer callbacks over it.
    "src\display32\d3d\d3d_vbpool.c",
    "src\display32\d3d\d3d_vbres.c",
    # T&L on the CPU for the draws the vertex kernels do not take, through
    # the reference evaluator; pure and host-tested in
    # tests\host\test_d3d_tnl.c.
    "src\display32\r3d\r3d_tnl_ref.c",
    "src\display32\r3d\r3d_vs11.c",
    "src\display32\r3d\r3d_vs20.c",
    "src\display32\d3d\d3d_tnl_cpu.c",
    # A temporary instrument, d3d_dp2_ring.h.
    "src\display32\d3d\d3d_dp2_ring.c",
    "src\display32\d3d\d3d_select.c",
    "src\display32\d3d\d3d_mach64_map.c",
    # The SiS 6326 3D engine: register words, the neutral draw to them, and
    # the engine that emits them.
    "src\chipsets\sis\sis6326_3d.c",
    "src\display32\d3d\d3d_sis6326_map.c",
    "src\display32\d3d\d3d_sis6326.c",
    # The MGA-2164W 3D engine: register words, triangle setup into
    # trapezoids, the neutral draw to them, and the engine that emits them.
    "src\chipsets\matrox\mga_3d.c",
    "src\chipsets\matrox\mga_setup.c",
    "src\display32\d3d\d3d_mga_map.c",
    "src\display32\d3d\d3d_mga.c",
    # The VSA-100 3D engine: setup-unit and pipeline register words, the
    # neutral draw to them, and the engine that writes them.
    "src\chipsets\tdfx\tdfx_3d.c",
    "src\display32\d3d\d3d_tdfx_map.c",
    "src\display32\d3d\d3d_hsw_map.c",
    "src\display32\d3d\d3d_tdfx.c",
    # The Rage 128 3D engine: CCE packet streams, the CCE microcode, the
    # neutral draw to them, and the engine that submits them by PIO.
    "src\chipsets\ati\rage128\r128_3d.c",
    "src\chipsets\ati\rage128\r128_cce_microcode.c",
    "src\display32\d3d\d3d_r128_map.c",
    "src\display32\d3d\d3d_r128.c",
    # The RS690 3D core: register values, the neutral draw to them, and
    # the engine that writes them with the CP off.
    "src\chipsets\ati\rs690\rs690_3d.c",
    # The X1300 (R500) on the same engine: the R500 fixup, rasterizer
    # setup and fragment programs over the RS690 builder's lists.
    "src\chipsets\ati\rv515\r500_fp.c",
    "src\chipsets\ati\rv515\rv515_3d.c",
    "src\display32\d3d\d3d_rs690_map.c",
    "src\display32\d3d\d3d_rs690.c",
    # The Radeon 9250's R200 3D engine: register values, the neutral draw
    # to them, and the engine that writes them with the CP off.
    "src\chipsets\ati\rv280\rv280_3d.c",
    "src\display32\d3d\d3d_rv280_map.c",
    "src\display32\d3d\d3d_rv280.c",
    # The GeForce FX 5200's Rankine 3D engine: the neutral draw to the
    # builder state (nv34_3d.c, above), and the engine that sends it.
    "src\display32\d3d\d3d_nv34_map.c",
    "src\display32\d3d\d3d_nv34.c",
    # The RIVA 128 D3D object: swizzled texture copies and PIO methods.
    "src\display32\d3d\d3d_nv3.c",
    "src\display32\d3d\d3d_hsw.c",
    "src\display32\d3d\d3d_g4.c",
    # Engine-placed surface blocks, shared by the Mach64 and Gen3.
    "src\display32\d3d\d3d_place.c",
    "src\display32\d3d\d3d_mach64.c",
    "src\display32\d3d\d3d_rage2.c",
    # The 1.31 depth conversion, kept in its own translation unit so the host
    # build can compile and test it without the DDHAL around it.
    "src\display32\d3d\d3d_zfixed.c",
    "src\display32\d3d\d3d_virge.c",
    # The software rasterizer's arithmetic, on the same terms as d3d_zfixed.c
    # above and before the engine that calls it.
    "src\display32\d3d\d3d_raster.c",
    "src\display32\d3d\d3d_soft.c"
    # Some of its rows on the cores VelocityCore runs, and VelocityCore's own
    # library, carried unchanged (src\velocitycore\README.md).
    "src\display32\d3d\d3d_soft_rows.c"
    "src\display32\d3d\d3d_share_heap.c"
    "src\velocitycore\velcore.c"
    "src\display32\d3d\d3d_i9xx.c"
    "src\display32\d3d\d3d_i9xx_target.c"
    # DirectX 9's states and volumes in Gen3's terms, likewise.
    "src\display32\d3d\d3d_i9xx_dx9.c"
    # The Gen3 stream builders and the allowlist, shared verbatim with
    # the 16-bit driver and the host suite. One HAL binary carries every
    # engine, so these link here for the same reason the ViRGE's do -
    # and sharing the sources is what keeps the stream the HAL submits
    # and the stream the diagnostics submit the same code.
    "src\chipsets\intel\i9xx_ring.c"
    "src\chipsets\intel\i9xx_float.c"
    "src\chipsets\intel\i9xx_3d.c"
    "src\chipsets\intel\i9xx_fragprog.c"
    # The fog programs and their constant: HAL only, kept out of the 16-bit
    # driver's I9XXCODE segment.
    "src\chipsets\intel\i9xx_fog.c"
    # The two-unit program, constants and vertex run: HAL only, likewise.
    "src\chipsets\intel\i9xx_multitex.c"
    # Vertices from a buffer: the packets, the copy and the arena. HAL only.
    "src\chipsets\intel\i9xx_vbuf.c"
    # DirectX 9's states over a built block. HAL only, likewise.
    "src\chipsets\intel\i9xx_dx9.c"
    "src\chipsets\intel\i9xx_arena.c"
    # Pixel shaders (docs\plans\gen3-ps11-pixel-shaders.md): the fragment
    # program encoder, the PS 1.1 translator, and the shader stream's
    # constants and vertex run. HAL only, likewise.
    "src\chipsets\intel\i9xx_fs.c"
    "src\chipsets\intel\i9xx_ps11.c"
    # Pixel shader 2.0 and 1.2-1.4 (docs\plans\gen3-ps20-pixel-shaders.md,
    # tests\host\test_i9xx_ps20.c). HAL only, likewise.
    "src\chipsets\intel\i9xx_ps20.c"
    "src\chipsets\intel\i9xx_shader.c"
    "src\chipsets\intel\i9xx_vertex.c"
    "src\chipsets\intel\i9xx_texture.c"
    "src\chipsets\intel\i9xx_scene.c"
    "src\chipsets\intel\i9xx_3d_decode.c"
    "src\chipsets\intel\i9xx_3d_stream.c"
    "src\chipsets\intel\i9xx_arm.c"
    # The scanline summary the draw path feeds once per boot.
    "src\chipsets\intel\i9xx_scanline.c"
    "src\chipsets\intel\i9xx_flip.c"
    "src\chipsets\intel\i9xx_blt.c"
)
$velocityCoreFlags = @("-i=$(Join-Path $repoRoot 'src\velocitycore\include')")
# The check V9XVCP.EXE runs (tools\diag\velcore_probe_win32.c), exported in a
# test build only.
if ($env:V9X_VELOCITYCORE_CHECK) {
    $sources += "src\display32\velcore_check.c"
    Write-Output "Test build: VelocityCore check exported"
}
# The software renderer's batch counts, for a measurement build only
# (docs\plans\software-d3d-batch-queue.md, step 2). Unset, none of it is in.
if ($env:V9X_SOFT_CENSUS) {
    $velocityCoreFlags += "-dV9X_SOFT_CENSUS_BUILD"
    $sources += "src\common\soft_census.c"
    $sources += "src\display32\d3d\d3d_soft_census.c"
    Write-Output "Measurement build: software batch counts"
}
$dll = Join-Path $outputDir "v9xhal.dll"
$mapFile = Join-Path $outputDir "v9xhal.map"
$linkFile = Join-Path $outputDir "v9xhal.lnk"

$objects = @()
$objectNames = @{}
foreach ($relative in $sources) {
    $source = Join-Path $repoRoot $relative
    if (-not (Test-Path -LiteralPath $source)) {
        throw "DirectDraw HAL source is missing: $relative"
    }
    $name = [IO.Path]::GetFileNameWithoutExtension($source)
    if ($objectNames.ContainsKey($name)) {
        throw ("Two DirectDraw HAL sources share the base name '$name': " +
               "$($objectNames[$name]) and $relative.")
    }
    $objectNames[$name] = $relative
    $object = Join-Path $outputDir "$name.obj"
    # The Mach64's per-triangle path (its builders, map and engine) is
    # optimised; it runs per register write under Quake 2 (2026-09-29).
    # So is the Rage II's, whose CPU triangle setup is most of a Quake 2
    # frame (2026-10-03). Everything else keeps the code generation its
    # hardware measured. The Direct3D core and its list, clip and cull, and
    # the Rage 128's draw path, are optimised too: unoptimised, 3DMark 2000
    # on A8U4I5 spent half the CPU in them at 2% ring wait (2026-10-24,
    # docs\plans\d3d-core-throughput.md). So are the DrawPrimitives2 walker
    # and FVF conversion, the record run and the state translation, which
    # every DDI 6 triangle passes through once the Rage 128 gives every
    # program DDI 6 (2026-10-24, review item 4). The HD 4600's draw path
    # and the shared fog, placement, handle, T&L, raster and selection code
    # with the flip layer (ddhal_core) are optimised since 2026-12-13: on
    # the i5-4570 DB3D's per-triangle and per-call rows fell by a median
    # 10 % (DB3D8 7 %), fill rows unchanged, V9XD32 passing in all four
    # modes (docs\decisions\2026-12-13-haswell-hal-ox.md and its -v9xd32
    # record). The Gen3 files were tried too and moved nothing on the
    # netbook, whose hot code was already in this list
    # (docs\decisions\2026-12-13-netbook-hal-ox.md), so they stay out.
    $optimise = @()
    if ($name -match 'mach64|rage2|^d3d_core$|^d3d_(dp2|state)$|^r3d_(clip|cull|records)$|^d3d_r128(_map)?$|^r128_(3d|cce|ring)$' -or
        $name -match '^d3d_hsw(_map)?$|^hsw_(3d|pipe|vs|ps11|ps20)$|^eng_hsw$|^ddhal_core$|^d3d_(fog|place|handles|tnl|raster|select)$') {
        $optimise = @('-ox')
    }
    # VelocityCore's own flags (its scripts\build.ps1), with which it was tested.
    if ($name -eq 'velcore') {
        $optimise = @('-zls', '-5s', '-oxs')
    }
    & $compiler "-bt=nt" "-bd" "-zq" "-wx" "-we" "-zl" "-s" @optimise `
        "-i=$includeDir" "-i=$privateIncludeDir" @velocityCoreFlags `
        "-dV9X_BUILD_ID=`"$BuildId`"" "-fo=$object" $source
    if ($LASTEXITCODE -ne 0) {
        throw "Open Watcom failed to compile $relative."
    }
    $objects += $object
}

# No HAL function may reserve a large stack frame. The HAL runs on the
# calling application's thread, and a callback that makes the first touch of
# a new stack page can kill the process instead of growing the stack:
# Final Reality died that way on a 6 KB frame that nothing flagged
# (docs\issues\2026-09-30-final-reality-robots-faults-inside-drawprimitives-on-the-netbook.md).
# Frames are read from each object's prologue, `sub esp,<n>`; large buffers
# belong in file-scope storage, as d3d_core.c explains beside
# v9x_d3d_list_staging. An exemption names the function and why no HAL
# callback reaches it.
$frameLimit = 2048
$frameExempt = @{
    # Phase 5 scene capture: called by the 16-bit driver only
    # (intel_3d16.c, intel_exec16.c); nothing in src\display32 calls it.
    "v9x_i9xx_scene_combined_crc_" = 2372
}
$frameViolations = @()
foreach ($object in $objects) {
    $function = ""
    foreach ($line in @(& $disassembler $object)) {
        if ($line -match '^\S+\s+(\w+):$') {
            $function = $Matches[1]
            continue
        }
        if ($line -notmatch 'sub\s+esp,0x([0-9A-Fa-f]+)') {
            continue
        }
        $frame = [Convert]::ToInt32($Matches[1], 16)
        if ($frame -le $frameLimit) {
            continue
        }
        if ($frameExempt.ContainsKey($function) -and
            $frame -le $frameExempt[$function]) {
            continue
        }
        $frameViolations += ("{0} in {1}: {2} bytes" -f `
            $function, [IO.Path]::GetFileName($object), $frame)
    }
    if ($LASTEXITCODE -ne 0) {
        throw "Open Watcom could not disassemble $object."
    }
}
if ($frameViolations.Count -ne 0) {
    throw ("DirectDraw HAL stack frames over $frameLimit bytes:`n  " +
           ($frameViolations -join "`n  "))
}

$linkLines = @(
    "format windows nt dll",
    "runtime windows=4.0",
    "option quiet",
    "option nodefaultlibs",
    "option start='_V9xHalEntry@12'",
    "alias '__DLLstart_'='_V9xHalEntry@12'",
    ("option offset=0x{0:X8}" -f $imageBase),
    "option map='$mapFile'",
    "option modname='V9XHAL'",
    "export DriverInit='_DriverInit@4'",
    # The private render interface the OpenGL ICD negotiates with
    # (include\velocity9x\r3d_abi.h; docs\plans\opengl-1.1-icd.md, Phase 3).
    "export V9xRenderInterface='_V9xRenderInterface@8'",
    "name '$dll'"
) + @($objects | ForEach-Object { "file '$_'" }) + @(
    "library '$kernel32'"
)
if ($env:V9X_VELOCITYCORE_CHECK) {
    $linkLines += "export V9xVelocityCoreCheck='_V9xVelocityCoreCheck@16'"
}
Set-Content -LiteralPath $linkFile -Encoding Ascii -Value $linkLines
& $linker "@$linkFile"
if ($LASTEXITCODE -ne 0) {
    throw "Open Watcom failed to link the DirectDraw HAL DLL."
}
# Before the section pass below, which then marks .rsrc shared with the rest.
Add-V9xVersionResource -RepoRoot $repoRoot -WatcomRoot $watcomRoot -Image $dll `
    -BuildId $BuildId -FileDescription 'Velocity9x DirectDraw and Direct3D HAL' `
    -Kind dll

$bytes = [System.IO.File]::ReadAllBytes($dll)
if ($bytes.Length -lt 0x100 -or $bytes[0] -ne 0x4d -or $bytes[1] -ne 0x5a) {
    throw "The DirectDraw HAL output is not an MZ image."
}
$peOffset = [System.BitConverter]::ToInt32($bytes, 0x3c)
if ($bytes[$peOffset] -ne 0x50 -or $bytes[$peOffset + 1] -ne 0x45) {
    throw "The DirectDraw HAL output is not a PE image."
}
$sectionCount = [System.BitConverter]::ToUInt16($bytes, $peOffset + 6)
$optionalHeaderSize = [System.BitConverter]::ToUInt16($bytes, $peOffset + 20)
$optionalHeader = $peOffset + 24
$magic = [System.BitConverter]::ToUInt16($bytes, $optionalHeader)
if ($magic -ne 0x10b) {
    throw "The DirectDraw HAL is not a PE32 image."
}
$actualBase = [System.BitConverter]::ToUInt32($bytes, $optionalHeader + 28)
if ($actualBase -ne [uint32]$imageBase) {
    throw ("The DirectDraw HAL image base is 0x{0:X8}, expected 0x{1:X8}." `
        -f $actualBase, [uint32]$imageBase)
}

# Mark every section shared so the image behaves as one global instance in
# the Win9x shared arena (IMAGE_SCN_MEM_SHARED = 0x10000000).
$sectionTable = $optionalHeader + $optionalHeaderSize
$sharedNames = @()
for ($index = 0; $index -lt $sectionCount; $index++) {
    $section = $sectionTable + $index * 40
    $name = ([System.Text.Encoding]::ASCII.GetString($bytes, $section, 8)).TrimEnd([char]0)
    $flags = [System.BitConverter]::ToUInt32($bytes, $section + 36)
    $flags = $flags -bor 0x10000000
    [Array]::Copy([System.BitConverter]::GetBytes($flags), 0, $bytes, $section + 36, 4)
    $sharedNames += $name
}

# wlink writes DGROUP's _BSS into the file as zeros: 2.6 MB of 1.4.0's
# 4.28 MB, which put V9XHAL.DLL over the 4 MiB every installed V9XUPD.EXE
# can unpack. A PE loader zero-fills a section past SizeOfRawData up to
# VirtualSize, so a writable data section's trailing zeros are cut from the
# file and the sections after it move down. Only where VirtualSize covers
# the whole raw size: wlink leaves VirtualSize 0 on .edata, .reloc and
# .rsrc, whose mapped size is then the raw size itself.
$fileAlignment = [System.BitConverter]::ToUInt32($bytes, $optionalHeader + 36)
$trimmed = 0
for ($index = 0; $index -lt $sectionCount; $index++) {
    $section = $sectionTable + $index * 40
    $virtualSize = [System.BitConverter]::ToUInt32($bytes, $section + 8)
    $rawSize = [System.BitConverter]::ToUInt32($bytes, $section + 16)
    $rawPointer = [System.BitConverter]::ToUInt32($bytes, $section + 20)
    $flags = [System.BitConverter]::ToUInt32($bytes, $section + 36)
    # IMAGE_SCN_MEM_WRITE | IMAGE_SCN_CNT_INITIALIZED_DATA, as a uint32:
    # PowerShell reads the literal 0x80000040 as a negative int32.
    $writableDataFlags = [uint32]2147483712
    $writableData = ([uint32]$flags -band $writableDataFlags) -eq $writableDataFlags
    if (-not $writableData -or $rawSize -eq 0 -or $virtualSize -eq 0) {
        continue
    }
    $used = $rawSize
    while ($used -gt 0 -and $bytes[$rawPointer + $used - 1] -eq 0) {
        $used--
    }
    $keep = [uint32]([Math]::Ceiling($used / $fileAlignment) * $fileAlignment)
    if ($keep -ge $rawSize) {
        continue
    }
    $cut = $rawSize - $keep
    $after = $rawPointer + $rawSize
    $shrunk = New-Object byte[] ($bytes.Length - $cut)
    [Array]::Copy($bytes, 0, $shrunk, 0, $rawPointer + $keep)
    [Array]::Copy($bytes, $after, $shrunk, $rawPointer + $keep, $bytes.Length - $after)
    $bytes = $shrunk
    [Array]::Copy([System.BitConverter]::GetBytes([uint32]$keep), 0, $bytes, $section + 16, 4)
    for ($other = 0; $other -lt $sectionCount; $other++) {
        $otherSection = $sectionTable + $other * 40
        $otherPointer = [System.BitConverter]::ToUInt32($bytes, $otherSection + 20)
        if ($otherPointer -ge $after) {
            [Array]::Copy([System.BitConverter]::GetBytes([uint32]($otherPointer - $cut)),
                0, $bytes, $otherSection + 20, 4)
        }
    }
    $trimmed += $cut
}
[System.IO.File]::WriteAllBytes($dll, $bytes)

$dumpText = (@(& $dumper -e $dll 2>&1)) -join "`n"
if ($LASTEXITCODE -ne 0) {
    throw "Open Watcom could not inspect the DirectDraw HAL DLL."
}
if ($dumpText -notmatch "DriverInit") {
    throw "The DirectDraw HAL DLL does not export DriverInit."
}
if ($dumpText -notmatch "V9xRenderInterface") {
    throw "The DirectDraw HAL DLL does not export V9xRenderInterface."
}
$dllNames = [regex]::Matches($dumpText, "DLL name = <([^>]+)>") |
    ForEach-Object { $_.Groups[1].Value.ToUpperInvariant() } |
    Sort-Object -Unique
$unexpectedDlls = @($dllNames | Where-Object { $_ -notin @("KERNEL32.DLL") })
if ($unexpectedDlls.Count -ne 0 -or
    $dumpText -match "GetCommandLineW|GetModuleFileNameW|__CHK") {
    throw "The DirectDraw HAL DLL contains an incompatible runtime import."
}
foreach ($requiredApi in @("CloseHandle", "CreateFileA", "FlushFileBuffers",
                            "SetUnhandledExceptionFilter", "WriteFile")) {
    if ($dumpText -notmatch [regex]::Escape($requiredApi)) {
        throw "The DirectDraw HAL DLL is missing import $requiredApi."
    }
}
$imageText = [System.Text.Encoding]::ASCII.GetString($bytes)
if (-not $imageText.Contains($BuildId)) {
    throw "The DirectDraw HAL DLL is missing the build identifier."
}

Write-Output "Built DirectDraw HAL DLL: $dll"
Write-Output ("Trailing zero data cut from the file: {0} bytes; {1} bytes left" `
    -f $trimmed, $bytes.Length)
Write-Output ("Image base 0x{0:X8}; shared sections: {1}" `
    -f [uint32]$imageBase, ($sharedNames -join ', '))
Write-Output "Verified imports: $(if ($dllNames) { $dllNames -join ', ' } else { 'none' })"
