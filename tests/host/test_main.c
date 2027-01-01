#include <stdio.h>
#include <string.h>

#include "velocity9x/build.h"
#include "velocity9x/components.h"
#include "velocity9x/backend_registry.h"
#include "velocity9x/matrox_mga.h"
#include "velocity9x/s3_virge.h"
#include "velocity9x/intel_gma.h"
#include "velocity9x/intel_gen3_3d.h"
#include "../../src/display32/d3d/d3d_raster.h"

/* tests\host\test_family_matrix.c: assertions against the manifest-generated
 * family matrix. It keeps its own failure count and returns it. */
unsigned int v9x_run_family_matrix_tests(void);

/* tests\host\test_hw16_modes.c: the per-family V9X_HW16_MODE tables against
 * the same generated matrix, same convention. */
unsigned int v9x_run_hw16_mode_tests(void);

/* tests\host\test_vbe_parse.c: the VBE 4F00h/4F01h result parsers, same
 * convention. */
unsigned int v9x_run_vbe_parse_tests(void);

/* tests\host\test_pe_export.c: the PE32 export-by-ordinal walk against a
 * synthetic image, same convention. */
unsigned int v9x_run_pe_export_tests(void);

/* tests\host\test_pe_import.c: the PE32 import-slot walk against a
 * synthetic image, same convention. */
unsigned int v9x_run_pe_import_tests(void);

/* tests\host\test_gl_dispatch.c: the generated OpenGL dispatch table's
 * order, shape and typed stubs, same convention. */
unsigned int v9x_run_gl_dispatch_tests(void);

/* tests\host\test_vbe_modes.c: runtime mode-table construction from the
 * family baseline plus the scanned BIOS list, same convention. */
unsigned int v9x_run_vbe_modes_tests(void);

/* tests\host\test_vbe_cache.c: what the mini-VDD's reported counts and status
 * flags permit a consumer to believe, same convention. */
unsigned int v9x_run_vbe_cache_tests(void);

/* tests\host\test_edid.c: EDID base-block parsing and its negative corpus,
 * same convention. */
unsigned int v9x_run_edid_tests(void);

/* tests\host\test_display_audio.c: HDMI audio sink, timings, DTO, AVI
 * and the DCE4 register list, same convention. */
unsigned int v9x_run_display_audio_tests(void);
/* tests\host\test_dcn21_audio.c: the DCN 2.1 DP audio register list
 * against the run measured on M-VEYK4N, same convention. */
unsigned int v9x_run_dcn21_audio_tests(void);
/* tests\host\test_psp12.c, test_gfxhub9.c, test_sdma41.c: the Cezanne's
 * PSP load list, GFXHUB setup and SDMA 4.1 packets against what V9XRNPS
 * ran on M-VEYK4N, same convention. */
unsigned int v9x_run_psp12_tests(void);
unsigned int v9x_run_gfxhub9_tests(void);
unsigned int v9x_run_sdma41_tests(void);
unsigned int v9x_run_gfx9_cp_tests(void);
unsigned int v9x_run_dcn21_scanout_tests(void);
unsigned int v9x_run_dcn21_palette_tests(void);
unsigned int v9x_run_dce_cursor_tests(void);
unsigned int v9x_run_cezanne_palette_tests(void);
/* tests\host\test_dcn21_overlay.c: the DCN 2.1 overlay's placement on
 * M-VEYK4N's desktop and panel, same convention. */
unsigned int v9x_run_dcn21_overlay_tests(void);
/* tests\host\test_gfx9_zorder.c: GFX9's SW_4KB_Z layout against addrlib's
 * Morton route, same convention. */
unsigned int v9x_run_gfx9_zorder_tests(void);
/* tests\host\test_gfx9_standard.c: GFX9's SW_4KB_S layout against
 * addrlib's micro-block and Morton route, same convention. */
unsigned int v9x_run_gfx9_standard_tests(void);

/* tests\host\test_atom_ddc.c: EDID over GPIO DDC against a simulated bus
 * and EEPROM, same convention. */
unsigned int v9x_run_atom_ddc_tests(void);

/* tests\host\test_vbios_panel.c: the panel-mode slot patch for Intel video
 * BIOSes, same convention. */
unsigned int v9x_run_vbios_panel_tests(void);

/* tests\host\test_atom_vesa.c: the AtomBIOS VESA timing patch, route M on
 * ATI, same convention. */
unsigned int v9x_run_atom_vesa_tests(void);
unsigned int v9x_run_image_fit_tests(void);

/* tests\host\test_mtrr.c: the write-combining decision, over the MSR states
 * ring 0 reports, same convention. */
unsigned int v9x_run_mtrr_tests(void);

/* tests\host\test_pat.c: the PAT write-combining decision, same convention. */
unsigned int v9x_run_pat_tests(void);

/* tests\host\test_heap_alias.c: DirectDraw's own mapping, same convention. */
unsigned int v9x_run_heap_alias_tests(void);

/* tests\host\test_update_proto.c: V9XUPD.EXE's URL, reply and version
 * handling, same convention. */
unsigned int v9x_run_update_proto_tests(void);

/* tests\host\test_crypto.c: SHA-256, SHA-512 and Ed25519 against the FIPS
 * 180 and RFC 8032 vectors, same convention. */
unsigned int v9x_run_crypto_tests(void);

/* tests\host\test_update_release.c: the signed release file's framing and
 * fields, same convention. */
unsigned int v9x_run_update_release_tests(void);

/* tests\host\test_inflate.c: Deflate, CRC-32 and the zip reader, same
 * convention. */
unsigned int v9x_run_inflate_tests(void);

/* tests\host\test_update_inf.c: the INF subset an update applies, same
 * convention. */
unsigned int v9x_run_update_inf_tests(void);

/* tests\host\test_d3dmode.c: which Direct3D back end the SYSTEM.INI setting
 * and the chip's engine descriptor resolve to, same convention. */
unsigned int v9x_run_d3dmode_tests(void);

/* tests\host\test_vsync.c: the [Velocity9x] VSync setting and the per-flip
 * decision the HAL asks of it, same convention. */
unsigned int v9x_run_vsync_tests(void);

/* tests\host\test_mode_trap.c: when the boot-time repair puts a mode back
 * after Windows fell back to 16 colours, same convention. */
unsigned int v9x_run_mode_trap_tests(void);

/* tests\host\test_native_size.c: the first-logon switch to the display's
 * own size, same convention. */
unsigned int v9x_run_native_size_tests(void);

/* tests\host\test_texfmt.c: which 32-bit texture layouts CanCreateSurface
 * refuses, against the published lists T22 measured. */
unsigned int v9x_run_texfmt_tests(void);

/* tests\host\test_avivo_lut.c: the AVIVO colour table's 10-bit packing of
 * the 8-bit gamma ramp. */
unsigned int v9x_run_avivo_lut_tests(void);

/* tests\host\test_flip_cursor.c: GDI's cursor taken from its CURSORSHAPE and
 * drawn into a flipped page. */
unsigned int v9x_run_flip_cursor_tests(void);
/* tests\host\test_window_fit.c: a full screen window whose inside is still
 * that of one with a title bar. */
unsigned int v9x_run_window_fit_tests(void);

/* tests\host\test_shadow.c: the vbe screen shadow's rectangle arithmetic,
 * same convention. */
unsigned int v9x_run_shadow_tests(void);

/* tests\host\test_convert16.c: 16 bpp modes on a card whose BIOS has
 * none, same convention. */
unsigned int v9x_run_convert16_tests(void);

/* tests\host	est_vbe_crtc.c: the full EDID detailed timing and the VBE 3.0
 * CRTC block built from it, same convention. */
unsigned int v9x_run_vbe_crtc_tests(void);

/* The ViRGE 1.31 depth conversion: the clamp that keeps sz = 1.0 from
 * becoming the x87 integer indefinite, and with it the near plane. The
 * converter uses Watcom's #pragma aux to test the HAL's actual x87 code. */
#ifdef __WATCOMC__
unsigned int v9x_run_d3d_zfixed_tests(void);
#endif

/* tests\host\test_d3d_raster.c: the CPU rasterizer's coverage rule, its
 * refusals and its Gouraud interpolation, same convention. */
unsigned int v9x_run_d3d_raster_tests(void);

/* tests\host\test_d3d_share_heap.c: texture storage for VelocityCore. */
unsigned int v9x_run_d3d_share_heap_tests(void);

/* tests\host\test_d3d_soft_queue.c: its draws queued for several processors
 * leave the bytes of drawing them in order. */
unsigned int v9x_run_d3d_soft_queue_tests(void);

/* tests\host\test_soft_census.c: the counts of a measurement build. */
unsigned int v9x_run_soft_census_tests(void);

/* tests\host\test_r3d_cull.c: which triangles D3DRENDERSTATE_CULLMODE
 * removes, in screen space where y grows down, and the caps gate. */
unsigned int v9x_run_r3d_cull_tests(void);

/* tests\host\test_r3d_clip.c: the neutral core's clipper and list builder
 * against what d3d_core.c did before the move, same convention. */
unsigned int v9x_run_r3d_clip_tests(void);
unsigned int v9x_run_r3d_line_tests(void);
unsigned int v9x_run_r3d_clear_tests(void);
/* tests\host\test_r3d_runs.c: the batches a merge of consecutive
 * DrawPrimitives records would build. */
unsigned int v9x_run_r3d_runs_tests(void);
unsigned int v9x_run_r3d_records_tests(void);
/* tests\host\test_r3d_validate.c: the render interface's validators. */
unsigned int v9x_run_r3d_validate_tests(void);
/* tests\host\test_r3d_tnl.c: the T&L key rule and reference evaluator. */
unsigned int v9x_run_r3d_tnl_tests(void);
/* tests\host\test_gl_state.c: the ICD's OpenGL context state. */
unsigned int v9x_run_gl_state_tests(void);
/* tests\host\test_gl_matrix.c: the ICD's matrix stacks. */
unsigned int v9x_run_gl_matrix_tests(void);
/* tests\host\test_gl_prim.c: the ICD's vertex pipeline. */
unsigned int v9x_run_gl_prim_tests(void);
/* tests\host\test_gl_texture.c: the ICD's texture objects and images. */
unsigned int v9x_run_gl_texture_tests(void);
/* tests\host\test_gl_get.c: the ICD's state queries. */
unsigned int v9x_run_gl_get_tests(void);
/* tests\host\test_gl_pixels.c: glReadPixels' conversion. */
unsigned int v9x_run_gl_pixels_tests(void);
/* tests\host\test_gl_varray.c: vertex arrays. */
unsigned int v9x_run_gl_varray_tests(void);
/* tests\host\test_gl_attrib.c: the attribute stacks. */
unsigned int v9x_run_gl_attrib_tests(void);

/* tests\host\test_gl_light.c: OpenGL lighting state and its T&L key. */
unsigned int v9x_run_gl_light_tests(void);
/* tests\host\test_gl_texgen.c: texture coordinate generation. */
unsigned int v9x_run_gl_texgen_tests(void);
/* tests\host\test_gl_combine.c: GL combine to Direct3D stages. */
unsigned int v9x_run_gl_combine_tests(void);
/* tests\host\test_gl_dlist.c: display lists, the store and the generated
 * save and replay code. */
unsigned int v9x_run_gl_dlist_tests(void);
/* tests\host\test_glide_vertex.c: Glide vertices to the render interface's. */
unsigned int v9x_run_glide_vertex_tests(void);
/* tests\host\test_glide_texture.c: Glide texture memory and texel formats. */
unsigned int v9x_run_glide_texture_tests(void);
/* tests\host\test_glide_state.c: Glide state to the render interface's. */
unsigned int v9x_run_glide_state_tests(void);
unsigned int v9x_run_startup_logo_tests(void);
/* tests\host\test_glide3_layout.c: Glide 3 vertex layouts, texture info
 * and primitives in the shared engine's terms. */
unsigned int v9x_run_glide3_layout_tests(void);
/* tests\host\test_cif_vertex.c: ATI3DCIF vertices and primitives to the
 * render interface's triangles. */
unsigned int v9x_run_cif_vertex_tests(void);
/* tests\host\test_cif_state.c: ATI3DCIF state to the render interface's. */
unsigned int v9x_run_cif_state_tests(void);
/* tests\host\test_cif_texture.c: ATI3DCIF texel formats and levels. */
unsigned int v9x_run_cif_texture_tests(void);

/* tests\host\test_d3d_state.c: the Direct3D-to-neutral state routing and
 * the vocabulary's numbers against d3dtypes.h, same convention. */
unsigned int v9x_run_d3d_state_tests(void);

/* tests\host\test_d3d_fog.c: table fog as a per-vertex factor. */
unsigned int v9x_run_d3d_fog_tests(void);

/* tests\host\test_d3d_dp2.c: the DrawPrimitives2 command walker's record
 * layouts, strip winding, _IMM alignment and bounds. */
unsigned int v9x_run_d3d_dp2_tests(void);

/* tests\host\test_d3d_dp2_dx8.c: its DirectX 8 record lengths and
 * v9x_dp2_draw's stream draws. */
unsigned int v9x_run_d3d_dp2_dx8_tests(void);

/* tests\host\test_d3d_caps8.c: DDI 8's D3DCAPS8 and format list. */
unsigned int v9x_run_d3d_caps8_tests(void);
/* tests\host\test_d3d_caps9.c: DDI 9's D3DCAPS9 tail. */
unsigned int v9x_run_d3d_caps9_tests(void);
/* tests\host\test_d3d_dp2_dx9.c: the walker's DirectX 9 record lengths. */
unsigned int v9x_run_d3d_dp2_dx9_tests(void);
/* tests\host\test_d3d_shader9.c: shader tokens 1.0-3.0 into one list. */
unsigned int v9x_run_d3d_shader9_tests(void);
/* tests\host\test_d3d_sm_math.c: the interpreter's runtime-free maths. */
unsigned int v9x_run_d3d_sm_math_tests(void);
/* tests\host\test_d3d_shader9_ref.c: the reference interpreter. */
unsigned int v9x_run_d3d_shader9_ref_tests(void);
/* tests\host\test_d3d_shader9_vs_ref.c: the vs_1_1 reference. */
unsigned int v9x_run_d3d_shader9_vs_ref_tests(void);
/* tests\host\test_d3d_ps.c: the core's pixel shader state. */
unsigned int v9x_run_d3d_ps_tests(void);
/* tests\host\test_d3d_ps9.c: PS 2.0 core state (DirectX 9 step 4a). */
unsigned int v9x_run_d3d_ps9_tests(void);

/* tests\host\test_d3d_ps11.c: the pixel shader 1.0/1.1 parser. */
unsigned int v9x_run_d3d_ps11_tests(void);

/* tests\host\test_d3d_handles.c: DDI 7's CreateSurfaceEx handle table. */
unsigned int v9x_run_d3d_handles_tests(void);

/* tests\host\test_d3d_texslot.c: texture records placed by surface. */
unsigned int v9x_run_d3d_texslot_tests(void);

/* tests\host\test_d3d_sblock.c: DDI 7's state blocks. */
unsigned int v9x_run_d3d_sblock_tests(void);
/* tests\host\test_vm.c: the vm family's interface choice. */
unsigned int v9x_run_vm_tests(void);
/* tests\host\test_svga3d_cmd.c: the SVGA3D command words. */
unsigned int v9x_run_svga3d_cmd_tests(void);
/* tests\host\test_d3d_svga_map.c: the neutral draw to SVGA3D states. */
unsigned int v9x_run_d3d_svga_map_tests(void);
/* tests\host\test_d3d_svga_ps.c: PS 1.1 as SVGA3D's tokens. */
unsigned int v9x_run_d3d_svga_ps_tests(void);

/* tests\host\test_d3d_tnl.c: the Direct3D 7 T&L device's front end. */
unsigned int v9x_run_d3d_tnl_tests(void);

/* tests\host\test_d3d_vp.c: hardware vertex processing's declarations
 * and per-draw stream ranges. */
unsigned int v9x_run_d3d_vp_tests(void);

/* tests\host\test_d3d_vbpool.c: the resident buffer pool's blocks,
 * renames and stamps. */
unsigned int v9x_run_d3d_vbpool_tests(void);

/* tests\host\test_vi_fetch.c: GCN declaration types to buffer resource
 * word 3. */
unsigned int v9x_run_vi_fetch_tests(void);

/* tests\host\test_vi_vsfetch.c: the GCN fetch vertex shader against the
 * CPU's wide vertex, in the GCN model. */
unsigned int v9x_run_vi_vsfetch_tests(void);
/* tests\host\test_vi_vs.c: the vs_1_1 translator against the reference. */
unsigned int v9x_run_vi_vs_tests(void);
/* tests\host\test_d3d_ffvs.c: fixed function as a vs_1_1 program. */
unsigned int v9x_run_d3d_ffvs_tests(void);

/* tests\host\test_d3d_select.c: the fail-closed D3D engine selector for
 * every engine type, validity and the software override. */
unsigned int v9x_run_d3d_select_tests(void);

/* tests\host\test_d3d_mach64_map.c: V9X_R3D_DRAW to the Mach64 policy
 * request and draw state, through to the measured register words. */
unsigned int v9x_run_d3d_mach64_map_tests(void);

/* tests\host\test_d3d_sis6326_map.c: V9X_R3D_DRAW to SiS 6326 state,
 * texture and triangle words. */
unsigned int v9x_run_d3d_sis6326_map_tests(void);

/* tests\host\test_d3d_tdfx_map.c: V9X_R3D_DRAW to VSA-100 3D builder state
 * and vertices. */
unsigned int v9x_run_d3d_tdfx_map_tests(void);

/* tests\host\test_d3d_hsw_map.c: what the Haswell engine refuses of a
 * render-interface draw. */
unsigned int v9x_run_d3d_hsw_map_tests(void);

/* tests\host\test_d3d_mga_map.c: V9X_R3D_DRAW to MGA-2164W trapezoid
 * state, and its refusals. */
unsigned int v9x_run_d3d_mga_map_tests(void);

/* tests\host\test_donewait.c: whether the idle wait keeps spinning for a
 * 3D-done bit the part may not have, same convention. */
unsigned int v9x_run_donewait_tests(void);
unsigned int v9x_run_stallwait_tests(void);
/* tests\host\test_drawnote.c: whether the present trace records a draw,
 * which turns on a submission having happened rather than on the backend's
 * return value. */
unsigned int v9x_run_drawnote_tests(void);
/* tests\host\test_trace_fold.c: the HAL trace ring counting a repeat on
 * the entry already there rather than appending it. */
unsigned int v9x_run_trace_fold_tests(void);
/* tests\host\test_diag_log.c: when an appended diagnostic log rolls over
 * to .OLD, and the name it takes. */
unsigned int v9x_run_diag_log_tests(void);
/* tests\host\test_diag_identity.c: the trace snapshot's process table and
 * text copies, same convention. */
unsigned int v9x_run_diag_identity_tests(void);
/* tests/host/test_i9xx_wm.c: the Gen3 display FIFO watermark arithmetic,
 * settled here because the machine it runs on has no network. */
unsigned int v9x_run_i9xx_cover_tests(void);
unsigned int v9x_run_i9xx_depth_tests(void);
unsigned int v9x_run_i9xx_wm_tests(void);
/* tests\host\test_surface_range.c: a render target's footprint against
 * stolen memory and the texture pool
 * (docs\plans\gen3-render-targets-in-the-pool.md). */
unsigned int v9x_run_surface_range_tests(void);
/* tests\host\test_i9xx_pool.c: the Gen3 texture pool's size, place and
 * page-list checks (docs\plans\intel-gen3-system-memory-textures.md). */
unsigned int v9x_run_i9xx_pool_tests(void);
/* tests\host\test_i9xx_vbuf.c: Gen3 vertices from a buffer
 * (docs\plans\gen3-vertex-buffers.md). */
unsigned int v9x_run_i9xx_vbuf_tests(void);
unsigned int v9x_run_i9xx_dx9_tests(void);
/* tests\host\test_frame_grab.c: the flip-path frame grab's read plan, pixel
 * decode, BMP layout and schedule. */
unsigned int v9x_run_frame_grab_tests(void);
/* tests\host\test_blt_key.c: source colour-keyed copies (DDBLT_KEYSRC). */
unsigned int v9x_run_blt_key_tests(void);

/* tests\host\test_blt_mask.c: masked 32-bit fills (depth or stencil only). */
unsigned int v9x_run_blt_mask_tests(void);
/* tests\host\test_blt_present.c: which copies the Blt callback takes. */
unsigned int v9x_run_blt_present_tests(void);

/* tests\host\test_i9xx_mmio.c: read-only Gen3 fingerprint decoding. */
unsigned int v9x_run_i9xx_mmio_tests(void);

/* tests\host\test_i9xx_gtt.c: streaming Gen3 GTT inventory. */
unsigned int v9x_run_i9xx_gtt_tests(void);

/* tests\host\test_intel_hsw.c: Haswell config-space layout and GTT PTE. */
unsigned int v9x_run_intel_hsw_tests(void);

/* tests\host\test_intel_hsw_eu.c: Gen7.5 EU instruction encoding. */
unsigned int v9x_run_intel_hsw_eu_tests(void);

/* tests\host\test_intel_hsw_vs.c: vertex kernels from a T&L key, run in
 * the host EU model (hsw_eu_sim.c) against the reference evaluator. */
unsigned int v9x_run_intel_hsw_vs_tests(void);

/* tests\host\test_intel_hsw_vs11.c: Direct3D 8 vertex shaders, the
 * interpreter by hand and the kernels against it in the host EU model. */
unsigned int v9x_run_intel_hsw_vs11_tests(void);

/* tests\host\test_intel_hsw_ps11.c: pixel shader 1.x kernels in the host
 * EU model against the reference interpreter. */
unsigned int v9x_run_intel_hsw_ps11_tests(void);

/* tests\host\test_intel_hsw_ps20.c: pixel shader 2.0 kernels in the host
 * EU model against the shared reference interpreter. */
unsigned int v9x_run_intel_hsw_ps20_tests(void);

/* tests\host\test_intel_hsw_3d.c: Gen7.5 3D packets, state, checker. */
unsigned int v9x_run_intel_hsw_3d_tests(void);

/* tests\host\test_intel_snb_3d.c: Gen6 3D packets and state. */
unsigned int v9x_run_intel_snb_3d_tests(void);

/* tests\host\test_intel_hsw_pipe.c: Haswell pipelined submission slots,
 * sequences and kernel signatures. */
unsigned int v9x_run_intel_hsw_pipe_tests(void);

/* tests\host\test_intel_hsw_fetch.c: Haswell DirectX 9 vertices read from
 * the runtime's layout, against the CPU's conversion. */
unsigned int v9x_run_intel_hsw_fetch_tests(void);

/* tests\host\test_d3d_cut.c: the depth cut for draws read in place. */
unsigned int v9x_run_d3d_cut_tests(void);

/* tests\host\test_d3d_vs9_funcs.c: DirectX 9's vertex shader functions. */
unsigned int v9x_run_d3d_vs9_funcs_tests(void);
/* tests\host\test_d3d_query.c: Direct3D 9's queries. */
unsigned int v9x_run_d3d_query_tests(void);

/* tests\host\test_d3d_stretch.c: StretchRect's linear filter. */
unsigned int v9x_run_d3d_stretch_tests(void);

/* tests\host\test_intel_hsw_display.c: Haswell plane base and vblank. */
unsigned int v9x_run_intel_hsw_display_tests(void);
/* tests\host\test_panel_controls.c: the panel profile and the Haswell
 * panel backend. */
unsigned int v9x_run_panel_controls_tests(void);
/* tests\host\test_intel_g4.c: GM965 EU encoder, kernels, state, batch. */
unsigned int v9x_run_intel_g4_tests(void);

/* tests\host\test_i9xx_ring.c: Phase 4 sandbox and packet policy. */
unsigned int v9x_run_i9xx_ring_tests(void);

/* tests\host\test_i9xx_blt.c: DirectDraw 2D blit builders and allowlist. */
unsigned int v9x_run_i9xx_blt_tests(void);

/* tests\host\test_i9xx_gdi.c: GDI copies on the blitter, bands and stream. */
unsigned int v9x_run_i9xx_gdi_tests(void);

/* tests\host\test_i9xx_cursor.c: the hardware cursor's shape and registers. */
unsigned int v9x_run_i9xx_cursor_tests(void);

/* tests\host\test_i9xx_arm.c: one-shot Phase 4 arm contract. */
unsigned int v9x_run_i9xx_arm_tests(void);

/* tests\host	est_i9xx_3d.c: Phase 5 float transport, builders,
 * golden stream and decoder. */
unsigned int v9x_run_i9xx_3d_tests(void);

/* tests\host\test_i9xx_fs.c: the Gen3 fragment-program encoder and the
 * host model of the program (i9xx_fs_sim.c). */
unsigned int v9x_run_i9xx_fs_tests(void);

/* tests\host\test_i9xx_ps11.c: pixel shader 1.x programs for Gen3 in the
 * host fragment-program model, held to the reference interpreter. */
unsigned int v9x_run_i9xx_ps11_tests(void);

/* tests\host\test_i9xx_ps20.c: pixel shader 2.0 programs for Gen3 in the
 * same model, held to the shared reference interpreter (Gen3 PS 2.0
 * step G2). */
unsigned int v9x_run_i9xx_ps20_tests(void);

/* tests\host\test_i9xx_shader.c: the Gen3 shader stream's state block,
 * constants packet and vertex run. */
unsigned int v9x_run_i9xx_shader_tests(void);

/* tests\host\test_mach64_engine.c: exact FIFO batches, bounded waits,
 * reset/replay ordering and the CPU-read cache boundary. */
unsigned int v9x_run_mach64_engine_tests(void);

/* tests\host\test_rage2_trap.c: the Rage II trapezoid register encoding,
 * its bit layout, trigger order and target bounds. */
unsigned int v9x_run_rage2_trap_tests(void);

/* tests\host\test_sis6326_engine.c: SiS 6326 fill and copy register values
 * against the stock driver's measured fill and the datasheet. */
unsigned int v9x_run_sis6326_engine_tests(void);

/* tests\host\test_mga_engine.c: MGA-2064W fill and copy register values
 * against the MGA-1064SG specification's encodings and limits. */
unsigned int v9x_run_mga_engine_tests(void);

/* tests\host\test_mga_bars.c: which BAR is a Matrox control aperture, on
 * the BAR values each source recorded. */
unsigned int v9x_run_mga_bars_tests(void);

/* tests\host\test_vsa100_decode.c: VSA-100 memory, tile-boundary and PLL
 * decodes against the Mini-Me's measured registers. */
unsigned int v9x_run_vsa100_decode_tests(void);

/* tests\host\test_tdfx_2d.c: VSA-100 2D fill and copy register values
 * against the Napalm section 7 encodings. */
unsigned int v9x_run_tdfx_2d_tests(void);

/* tests\host\test_nv3_2d.c: RIVA 128 bring-up, fill and copy writes
 * against rivafb's tables and the Phase 3 probe's measurements. */
unsigned int v9x_run_nv3_2d_tests(void);

/* tests\host\test_nv34_2d.c: GeForce FX 5200 bring-up, fill and copy
 * words against xf86-video-nv's NV30 path and the Phase 4 probe. */
unsigned int v9x_run_nv34_2d_tests(void);

/* tests\host\test_nv34_3d.c: GeForce FX 5200 3D object, setup and
 * first-draw words against nouveau's NV30 path. */
unsigned int v9x_run_nv34_3d_tests(void);

/* tests\host\test_nv3_3d.c: RIVA 128 D3D object, state, vertex and
 * swizzle words against what /d3d and /d3dstate drew. */
unsigned int v9x_run_nv3_3d_tests(void);

/* tests\host\test_nv50_grctx.c: the NV50 context program generator's
 * structure on the GT218's inputs. */
unsigned int v9x_run_nv50_grctx_tests(void);

/* tests\host\test_nv50_chan.c: the GT218 channel, VM, objects and 2D
 * pushbuffer words against nouveau's encodings. */
unsigned int v9x_run_nv50_chan_tests(void);

/* tests\host\test_ga102_chan.c: the RTX 3080's channel, page directory
 * and copy engine words against nouveau's and NVIDIA's encodings. */
unsigned int v9x_run_ga102_chan_tests(void);

/* tests\host\test_gf108_chan.c: the GT 630's channel, page directory and
 * copy engine words against nouveau's encodings. */
unsigned int v9x_run_gf108_chan_tests(void);

/* tests\host\test_gf108_gr.c: its graphics start-up against nouveau's
 * register writes, and the 2D class's words. */
unsigned int v9x_run_gf108_gr_tests(void);
/* tests\host\test_gf108_d3d.c and test_gf108_ps11.c: its Direct3D words and
 * programs. */
unsigned int v9x_run_gf108_d3d_tests(void);
unsigned int v9x_run_gf108_ps11_tests(void);

/* The RTX 3080 3D host step: instruction words and schedules, shader
 * headers, state and draw words, and the owner-supplied file check. */
unsigned int v9x_run_ga102_shader_tests(void);
unsigned int v9x_run_ga102_3d_tests(void);
unsigned int v9x_run_ga102_d3d_tests(void);
unsigned int v9x_run_ga102_ps11_tests(void);
unsigned int v9x_run_ga102_files_tests(void);
unsigned int v9x_run_ga102_gr_tests(void);
unsigned int v9x_run_ga102_start_tests(void);

/* tests\host\test_nv50_init.c: the GT218 register bring-up list against
 * the sequence the step 3 probe ran. */
unsigned int v9x_run_nv50_init_tests(void);

/* tests\host\test_nv50_clk.c: the G96 reclock list against the script
 * V9XN5MM /reclock ran on M-Z2T02D. */
unsigned int v9x_run_nv50_clk_tests(void);

/* tests\host\test_nv50_3d.c: the GT218 Tesla 3D setup push and EXA's
 * programs against xf86-video-nouveau. */
unsigned int v9x_run_nv50_3d_tests(void);

/* tests\host\test_nv50_shader.c: the Tesla shader encoder rebuilding
 * EXA's programs word for word. */
unsigned int v9x_run_nv50_shader_tests(void);

/* tests\host\test_nv50_ps11.c: pixel shader 1.x programs for the GT218
 * in a model of the Tesla instructions, against the interpreter. */
unsigned int v9x_run_nv50_ps11_tests(void);

/* tests\host\test_nv50_d3d.c: the GT218 Direct3D programs, state and
 * vertices. */
unsigned int v9x_run_nv50_d3d_tests(void);

/* tests\host\test_d3d_nv50_map.c: the neutral draw to the GT218's Tesla
 * state. */
unsigned int v9x_run_d3d_nv50_map_tests(void);
/* tests\host\test_d3d_ga102_map.c: the neutral draw to the GA102's state. */
unsigned int v9x_run_d3d_ga102_map_tests(void);

/* tests\host\test_tdfx_hwc.c: Glide's EXT_HWC requests and the replies the
 * 3dfx driver builds for them. */
unsigned int v9x_run_tdfx_hwc_tests(void);

/* tests\host\test_tdfx_3d.c: VSA-100 setup-unit and pixel-pipeline register
 * values against the Napalm section 8 encodings. */
unsigned int v9x_run_tdfx_3d_tests(void);

/* tests\host\test_r128_2d.c: Rage 128 2D init, fill and copy register
 * values against xf86-video-r128's encodings. */
unsigned int v9x_run_r128_2d_tests(void);

/* tests\host\test_rs690_2d.c: RS690 2D init, fill and copy register
 * values against xf86-video-ati 6.14.6's MMIO EXA encodings. */
unsigned int v9x_run_rs690_2d_tests(void);

/* tests\host\test_rs690_3d.c: RS690 3D init, colour-buffer state and draw
 * register values against xf86-video-ati 6.14.6 and Mesa r300. */
unsigned int v9x_run_rs690_3d_tests(void);

/* tests\host\test_rs690_ring.c: RS690 CP start and PM4 packets against
 * Linux r100.c and r300d.h. */
unsigned int v9x_run_rs690_ring_tests(void);

/* tests\host\test_r500_fp.c: R500 fragment-program words against values
 * generated from Mesa r300_reg.h in xf86-video-ati's R500 shapes. */
unsigned int v9x_run_r500_fp_tests(void);

/* tests\host\test_rv515_3d.c: the RS690 3D lists through the R500 fixup,
 * and the R500 rasterizer setup and programs, against the programs
 * measured on M-5CAPM3's X1300. */
unsigned int v9x_run_rv515_3d_tests(void);

/* tests\host\test_eg_dma.c: Evergreen DMA fill and copy packets, run
 * through a model of the engine the write probe measured and compared
 * with a CPU rectangle operation. */
unsigned int v9x_run_eg_dma_tests(void);

/* tests\host\test_r6_dma.c: R6xx DMA fill and copy plans, run through two
 * models of the engine M-NZHWBR's probe measured (in order, and with every
 * read stale inside a submission) and compared with a CPU rectangle
 * operation. */
unsigned int v9x_run_r6_dma_tests(void);

/* tests\host\test_r6_3d.c: R6xx PM4 streams for the RV630's first draw:
 * packets and register offsets against xf86-video-ati and Linux r600d.h,
 * r600_gpu_init's RV630 numbers, xf86's default state, and the solid VS and
 * PS against xf86's own shader macros. */
unsigned int v9x_run_r6_3d_tests(void);

/* tests\host\test_vi_sdma.c: Carrizo SDMA packets from Evergreen's DMA
 * plans, run through a model of the engine the write probe measured, and
 * the generated microcode's edges. */
unsigned int v9x_run_vi_sdma_tests(void);

/* tests\host\test_carrizo_sclk.c: the sclk level Carrizo asks its SMU for,
 * from the SMU's own answers. */
unsigned int v9x_run_carrizo_sclk_tests(void);

/* tests\host\test_si_dma.c: Oland (SI) DMA packets from Evergreen's DMA
 * plans, run through a model of the engine as Linux drives it (nothing
 * measured), and the generated Oland microcode's edges. */
unsigned int v9x_run_si_dma_tests(void);

/* tests\host\test_atombios.c: the AtomBIOS interpreter on synthetic tables,
 * the SI clock policy, and W9QI0DAD's own VBIOS when V9X_OLAND_ROM and
 * V9X_OLAND_INI name it and a snapshot. */
unsigned int v9x_run_atombios_tests(void);

/* tests\host\test_si_gpu.c: Oland's generated gpu_init list against the
 * Linux values it comes from, and every entry inside SICP.VXD's windows. */
unsigned int v9x_run_si_gpu_tests(void);

/* tests\host\test_cik_shader.c: the GCN 3 to GCN 2 translation for
 * Mullins against LLVM's SI/CI and VI encodings, and every bring-up shader
 * translating whole. */
unsigned int v9x_run_cik_shader_tests(void);

/* tests\host\test_cik_gpu.c: Mullins' generated gpu_init list and CI
 * clear state against the Linux values they come from. */
unsigned int v9x_run_cik_gpu_tests(void);

/* tests\host\test_vi_3d.c: Carrizo GCN 3 encoders against LLVM's GFX8
 * assembler bytes, the bring-up shaders word for word, and the PM4 start
 * and solid-rectangle streams. */
unsigned int v9x_run_vi_3d_tests(void);

/* tests\host\test_gcn_sim.c: the GCN 3 one-pixel model against the
 * Direct3D pixel shaders that draw right on the cards, and each pixel
 * shader 1.1 instruction alone. */
unsigned int v9x_run_gcn_sim_tests(void);

/* tests\host\test_vi_ps11.c: pixel shader 1.x programs for GCN, run in the
 * GCN model against the reference interpreter. */
unsigned int v9x_run_vi_ps11_tests(void);

/* tests\host\test_vi_ps20.c: pixel shader 2.0 programs for GCN, run in the
 * GCN model against the DirectX 9 reference interpreter. */
unsigned int v9x_run_vi_ps20_tests(void);

/* tests\host\test_eg_shader.c: Evergreen shader words, held to Linux 3.9's
 * blit shaders bit for bit, and the Gouraud shaders' fields. */
unsigned int v9x_run_eg_shader_tests(void);

/* tests\host\test_ts_sim.c: the TeraScale shader core model, and the
 * shipped Evergreen shaders run in it against pixels read off a card. */
unsigned int v9x_run_ts_sim_tests(void);

/* tests\host\test_ts_ps11.c: pixel shaders 1.x translated for
 * TeraScale and run in that model against the interpreter. */
unsigned int v9x_run_ts_ps11_tests(void);

/* tests\host\test_ts_ps20.c: and pixel shader 2.0's, after
 * test_vi_ps20.c has handed it its corpus. */
unsigned int v9x_run_ts_ps20_tests(void);

/* tests\host\test_ts_vs.c: and vertex shaders 1.1 and 2.0, after
 * test_vi_vs.c has handed it its programs. */
unsigned int v9x_run_ts_vs_tests(void);

/* tests\host\test_ga102_ps20.c: and for the GA102, after both have. */
unsigned int v9x_run_ga102_ps20_tests(void);
/* tests\host\test_gf108_ps20.c: the same for the GT 630. */
unsigned int v9x_run_gf108_ps20_tests(void);
/* tests\host\test_gf108_tight.c: and with few registers. */
unsigned int v9x_run_gf108_tight_tests(void);

/* tests\host\test_ga102_vs.c: and vertex shaders, after test_ts_vs.c. */
unsigned int v9x_run_ga102_vs_tests(void);
/* tests\host\test_gf108_vs.c: the same for the GT 630. */
unsigned int v9x_run_gf108_vs_tests(void);
/* tests\host\test_gf108_clk.c: its clock step, and its BIOS's 1440x900. */
unsigned int v9x_run_gf108_clk_tests(void);

/* tests\host\test_cm_shader.c: Cayman (Trinity) shader words, held to Linux
 * 3.9's Cayman blit shaders bit for bit. */
unsigned int v9x_run_cm_shader_tests(void);

/* tests\host\test_cm_3d.c: Trinity's cayman_gpu_init writes and the render
 * backend map, the latter also against the Evergreen maps that drew. */
unsigned int v9x_run_cm_3d_tests(void);

/* tests\host\test_eg_3d.c: Evergreen PM4 streams, each packet's count
 * walked, against the words V9XEG3D sent. */
unsigned int v9x_run_eg_3d_tests(void);
unsigned int v9x_run_eg_ps11_draw_tests(void);

/* tests\host\test_d3d_eg_map.c: the neutral draw to Evergreen batch
 * state, its refusals, and the builder taking what it maps. */
unsigned int v9x_run_d3d_eg_map_tests(void);

/* tests\host\test_d3d_r6_map.c: the neutral draw to R6xx (HD 2600 XT)
 * batch state in Direct3D's order, and its refusals. */
unsigned int v9x_run_d3d_r6_map_tests(void);

/* tests\host\test_d3d_vi_map.c: the neutral draw to Carrizo TL-draw
 * state and its refusals. */
unsigned int v9x_run_d3d_vi_map_tests(void);

/* tests\host\test_r128_3d.c: Rage 128 CCE state and primitive streams
 * against Mesa's r128 encodings. */
unsigned int v9x_run_r128_3d_tests(void);

/* tests\host\test_d3d_r128_map.c: V9X_R3D_DRAW to Rage 128 3D builder
 * state, and the refusals. */
unsigned int v9x_run_d3d_r128_map_tests(void);

/* tests\host\test_d3d_rs690_map.c: V9X_R3D_DRAW to RS690 3D builder
 * state, and the refusals. */
unsigned int v9x_run_d3d_rs690_map_tests(void);

/* tests\host\test_d3d_rv280_map.c: V9X_R3D_DRAW to Radeon 9250 (R200)
 * 3D builder state, and the refusals. */
unsigned int v9x_run_d3d_rv280_map_tests(void);

/* tests\host\test_d3d_nv34_map.c: V9X_R3D_DRAW to GeForce FX 5200 (NV34)
 * 3D builder state, and the refusals. */
unsigned int v9x_run_d3d_nv34_map_tests(void);

/* tests\host\test_mga_3d.c: MGA-2164W trapezoid register values against
 * the MGA-2164W specification's edge terms, and the engine model. */
unsigned int v9x_run_mga_3d_tests(void);

/* tests\host\test_mga_setup.c: MGA-2164W triangle setup's coverage
 * against an exact per-row reference through the engine model, and its
 * Gouraud plane. */
unsigned int v9x_run_mga_setup_tests(void);

/* tests\host\test_vram_probe.c: the memory walk's plan, the size its
 * readback shows, and when the measurement overrides VBE 4F00h. */
unsigned int v9x_run_vram_probe_tests(void);

/* tests\host\test_sis6326_3d.c: SiS 6326 triangle register values against
 * SiS's own HAL as captured live and the datasheet. */
unsigned int v9x_run_sis6326_3d_tests(void);

/* tests\host\test_mach64_crtc.c: the Mach64 scanout start and blank
 * arithmetic, on the Rage IIC's measured timing. */
unsigned int v9x_run_mach64_crtc_tests(void);

/* tests\host\test_r128_crtc.c: the Rage 128 scanout start, flip status and
 * blank, on A8U4I5's register reads. */
unsigned int v9x_run_r128_crtc_tests(void);

/* tests\host\test_rv280_crtc.c: the Radeon 9250's scanout start, flip
 * status and blank, on M-HNBJNV's register reads. */
unsigned int v9x_run_rv280_crtc_tests(void);

/* tests\host\test_rv280_3d.c: the Radeon 9250's R200 3D init, colour
 * buffer and triangle lists, against xf86-video-ati's values. */
unsigned int v9x_run_rv280_3d_tests(void);

/* tests\host\test_r128_ring.c: the Rage 128 bus-master ring's placement,
 * size and free space, on A8U4I5's measured aperture. */
unsigned int v9x_run_r128_ring_tests(void);

/* tests\host\test_rage2_setup.c: triangle setup through the measured edge
 * model, pixel for pixel against an independent reference rasteriser. */
unsigned int v9x_run_rage2_setup_tests(void);

/* tests\host\test_rage2_draw.c: the Rage II Direct3D policy, state stream,
 * and the coverage of split trapezoids and split triangles. */
unsigned int v9x_run_rage2_draw_tests(void);

/* tests\host\test_mach64_policy.c: every accept and refuse boundary of
 * the Mach64 draw policy, and the texture light function it selects. */
unsigned int v9x_run_mach64_policy_tests(void);

/* tests\host\test_mach64_draw.c: the combined draw state against the
 * proven single-feature builders, and the setup packet. */
unsigned int v9x_run_mach64_draw_tests(void);

static unsigned int failures = 0u;

#define CHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #expression); \
        ++failures; \
    } \
} while (0)

struct capture_sink {
    struct v9x_log_record records[8];
    v9x_u16 count;
};

static v9x_status capture_log(void *context,
                              const struct v9x_log_record *record)
{
    struct capture_sink *sink = (struct capture_sink *)context;
    if (sink->count >= 8u) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    sink->records[sink->count++] = *record;
    return V9X_STATUS_OK;
}

static void test_mode_layout(void)
{
    struct v9x_mode_request request;
    struct v9x_mode_layout layout;

    request.width = 640u;
    request.height = 480u;
    request.bits_per_pixel = 8u;
    request.pitch_alignment = 8u;
    request.framebuffer_bytes = 4ul * 1024ul * 1024ul;
    CHECK(v9x_mode_calculate(&request, &layout) == V9X_STATUS_OK);
    CHECK(layout.pitch_bytes == 640ul);
    CHECK(layout.visible_bytes == 307200ul);
    CHECK(layout.offscreen_bytes == request.framebuffer_bytes - 307200ul);

    request.width = 641u;
    request.bits_per_pixel = 16u;
    CHECK(v9x_mode_calculate(&request, &layout) == V9X_STATUS_OK);
    CHECK(layout.pitch_bytes == 1288ul);

    request.bits_per_pixel = 24u;
    CHECK(v9x_mode_calculate(&request, &layout) == V9X_STATUS_OK);
    CHECK(layout.pitch_bytes == 1928ul);

    request.bits_per_pixel = 32u;
    CHECK(v9x_mode_calculate(&request, &layout) == V9X_STATUS_OK);
    CHECK(layout.pitch_bytes == 2568ul);

    /* The depths that divide into whole bytes are the supported set; 15bpp is
     * the one a VBE mode list will actually offer and the layout maths cannot
     * express, so it stays a refusal rather than rounding to 16. */
    request.bits_per_pixel = 15u;
    CHECK(v9x_mode_calculate(&request, &layout) == V9X_STATUS_UNSUPPORTED);

    request.bits_per_pixel = 8u;
    request.pitch_alignment = 3u;
    CHECK(v9x_mode_calculate(&request, &layout) == V9X_STATUS_INVALID_ARGUMENT);

    request.pitch_alignment = 8u;
    request.framebuffer_bytes = 1024ul;
    CHECK(v9x_mode_calculate(&request, &layout) ==
          V9X_STATUS_INSUFFICIENT_MEMORY);
}

static void test_mode_layout_rejects_bad_arguments(void)
{
    struct v9x_mode_request request;
    struct v9x_mode_layout layout;

    request.width = 640u;
    request.height = 480u;
    request.bits_per_pixel = 8u;
    request.pitch_alignment = 8u;
    request.framebuffer_bytes = 4ul * 1024ul * 1024ul;

    CHECK(v9x_mode_calculate(0, &layout) == V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_mode_calculate(&request, 0) == V9X_STATUS_INVALID_ARGUMENT);

    request.width = 0u;
    CHECK(v9x_mode_calculate(&request, &layout) == V9X_STATUS_INVALID_ARGUMENT);
    CHECK(layout.pitch_bytes == 0ul);
    CHECK(layout.visible_bytes == 0ul);
    CHECK(layout.offscreen_bytes == 0ul);
    request.width = 640u;

    request.height = 0u;
    CHECK(v9x_mode_calculate(&request, &layout) == V9X_STATUS_INVALID_ARGUMENT);
    request.height = 480u;

    request.pitch_alignment = 0u;
    CHECK(v9x_mode_calculate(&request, &layout) == V9X_STATUS_INVALID_ARGUMENT);
}

static void test_mode_layout_overflow(void)
{
    struct v9x_mode_request request;
    struct v9x_mode_layout layout;

    /* pitch 131072 * height 65535 exceeds 32 bits. */
    request.width = 65535u;
    request.height = 65535u;
    request.bits_per_pixel = 16u;
    request.pitch_alignment = 8u;
    request.framebuffer_bytes = 0xfffffffful;
    CHECK(v9x_mode_calculate(&request, &layout) == V9X_STATUS_INTEGER_OVERFLOW);
    CHECK(layout.pitch_bytes == 0ul);
    CHECK(layout.visible_bytes == 0ul);
    CHECK(layout.offscreen_bytes == 0ul);
}

static v9x_u32 prng_state = 0x12345678ul;

static v9x_u32 prng_next(void)
{
    prng_state = prng_state * 1664525ul + 1013904223ul;
    return prng_state;
}

static void test_mode_layout_properties(void)
{
    static const v9x_u16 alignments[8] = { 1u, 2u, 4u, 8u, 16u, 32u, 64u, 128u };
    struct v9x_mode_request request;
    struct v9x_mode_layout layout;
    v9x_u32 iteration;

    for (iteration = 0ul; iteration < 20000ul; ++iteration) {
        v9x_u32 raw_pitch;
        v9x_u32 alignment_mask;
        v9x_u32 pitch;
        v9x_status status;

        request.width = (v9x_u16)(prng_next() & 0xffffu);
        request.height = (v9x_u16)(prng_next() & 0xffffu);
        request.bits_per_pixel = ((prng_next() & 1ul) != 0ul) ? 16u : 8u;
        request.pitch_alignment = alignments[prng_next() & 7ul];
        request.framebuffer_bytes = prng_next();

        status = v9x_mode_calculate(&request, &layout);

        if (request.width == 0u || request.height == 0u) {
            CHECK(status == V9X_STATUS_INVALID_ARGUMENT);
            continue;
        }

        /* Small enough to compute exactly in 32 bits. */
        raw_pitch = (v9x_u32)request.width *
                    (v9x_u32)(request.bits_per_pixel / 8u);
        alignment_mask = (v9x_u32)request.pitch_alignment - 1ul;
        pitch = (raw_pitch + alignment_mask) & ~alignment_mask;

        /* Independent overflow decision via exact double arithmetic. */
        if ((double)pitch * (double)request.height > 4294967295.0) {
            CHECK(status == V9X_STATUS_INTEGER_OVERFLOW);
        } else if (pitch * (v9x_u32)request.height >
                   request.framebuffer_bytes) {
            CHECK(status == V9X_STATUS_INSUFFICIENT_MEMORY);
        } else {
            CHECK(status == V9X_STATUS_OK);
            CHECK(layout.pitch_bytes == pitch);
            CHECK(layout.pitch_bytes % request.pitch_alignment == 0ul);
            CHECK(layout.pitch_bytes >= raw_pitch);
            CHECK(layout.pitch_bytes - raw_pitch <
                  (v9x_u32)request.pitch_alignment);
            CHECK(layout.visible_bytes ==
                  pitch * (v9x_u32)request.height);
            CHECK(layout.offscreen_bytes ==
                  request.framebuffer_bytes - layout.visible_bytes);
        }

        if (status != V9X_STATUS_OK) {
            CHECK(layout.pitch_bytes == 0ul);
            CHECK(layout.visible_bytes == 0ul);
            CHECK(layout.offscreen_bytes == 0ul);
        }
    }
}

static void test_framebuffer_resource_validation(void)
{
    struct v9x_pci_bar_resource bar;
    struct v9x_framebuffer_binding binding;

    bar.physical_base = 0xe0000000ul;
    bar.aperture_bytes = 64ul * 1024ul * 1024ul;
    bar.flags = V9X_PCI_BAR_MEMORY | V9X_PCI_BAR_PREFETCHABLE;

    CHECK(v9x_framebuffer_validate_binding(&bar,
                                            4ul * 1024ul * 1024ul,
                                            0ul,
                                            &binding) == V9X_STATUS_OK);
    CHECK(binding.physical_base == bar.physical_base);
    CHECK(binding.aperture_bytes == bar.aperture_bytes);
    CHECK(binding.vram_bytes == 4ul * 1024ul * 1024ul);
    CHECK(binding.override_active == V9X_FALSE);

    CHECK(v9x_framebuffer_validate_binding(&bar,
                                            0ul,
                                            2ul * 1024ul * 1024ul,
                                            &binding) == V9X_STATUS_OK);
    CHECK(binding.vram_bytes == 2ul * 1024ul * 1024ul);
    CHECK(binding.override_active == V9X_TRUE);

    CHECK(v9x_framebuffer_validate_binding(0, 1ul, 0ul, &binding) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(binding.physical_base == 0ul);
    CHECK(v9x_framebuffer_validate_binding(&bar, 1ul, 0ul, 0) ==
          V9X_STATUS_INVALID_ARGUMENT);

    bar.flags = V9X_PCI_BAR_IO;
    CHECK(v9x_framebuffer_validate_binding(&bar, 1ul, 0ul, &binding) ==
          V9X_STATUS_UNSUPPORTED);
    bar.flags = V9X_PCI_BAR_MEMORY | V9X_PCI_BAR_64BIT;
    CHECK(v9x_framebuffer_validate_binding(&bar, 1ul, 0ul, &binding) ==
          V9X_STATUS_UNSUPPORTED);
    bar.flags = V9X_PCI_BAR_MEMORY | (v9x_u16)0x0010u;
    CHECK(v9x_framebuffer_validate_binding(&bar, 1ul, 0ul, &binding) ==
          V9X_STATUS_INVALID_ARGUMENT);

    bar.flags = V9X_PCI_BAR_MEMORY;
    bar.physical_base = 0ul;
    CHECK(v9x_framebuffer_validate_binding(&bar, 1ul, 0ul, &binding) ==
          V9X_STATUS_INVALID_ARGUMENT);
    bar.physical_base = 0xe0000000ul;
    bar.aperture_bytes = 3ul * 1024ul * 1024ul;
    CHECK(v9x_framebuffer_validate_binding(&bar, 1ul, 0ul, &binding) ==
          V9X_STATUS_INVALID_ARGUMENT);
    bar.aperture_bytes = 64ul * 1024ul * 1024ul;
    bar.physical_base = 0xe1000000ul;
    CHECK(v9x_framebuffer_validate_binding(&bar, 1ul, 0ul, &binding) ==
          V9X_STATUS_INVALID_ARGUMENT);

    bar.physical_base = 0xe0000000ul;
    CHECK(v9x_framebuffer_validate_binding(&bar,
                                            65ul * 1024ul * 1024ul,
                                            0ul,
                                            &binding) ==
          V9X_STATUS_INSUFFICIENT_MEMORY);
    CHECK(binding.physical_base == 0ul);
    CHECK(v9x_framebuffer_validate_binding(&bar, 0ul, 0ul, &binding) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

static void test_framebuffer_resource_properties(void)
{
    struct v9x_pci_bar_resource bar;
    struct v9x_framebuffer_binding binding;
    v9x_u32 iteration;

    for (iteration = 0ul; iteration < 10000ul; ++iteration) {
        v9x_u16 shift = (v9x_u16)(12u + (prng_next() % 16ul));
        v9x_u32 aperture = 1ul << shift;
        v9x_u32 vram = (prng_next() % aperture) + 1ul;

        bar.aperture_bytes = aperture;
        bar.physical_base = prng_next() & ~(aperture - 1ul);
        if (bar.physical_base == 0ul) {
            bar.physical_base = aperture;
        }
        bar.flags = V9X_PCI_BAR_MEMORY;
        if ((prng_next() & 1ul) != 0ul) {
            bar.flags |= V9X_PCI_BAR_PREFETCHABLE;
        }

        CHECK(v9x_framebuffer_validate_binding(&bar, vram, 0ul, &binding) ==
              V9X_STATUS_OK);
        CHECK(binding.physical_base == bar.physical_base);
        CHECK(binding.aperture_bytes == aperture);
        CHECK(binding.vram_bytes == vram);
        CHECK(binding.override_active == V9X_FALSE);

        bar.physical_base += 1ul;
        CHECK(v9x_framebuffer_validate_binding(&bar, vram, 0ul, &binding) ==
              V9X_STATUS_INVALID_ARGUMENT);
        CHECK(binding.physical_base == 0ul);
    }
}

static void test_probe_is_strict(void)
{
    struct v9x_backend_state state;
    struct v9x_pci_identity pci;
    struct v9x_pci_bar_resource bar;
    struct v9x_mode_request request;
    struct v9x_mode_layout layout;

    memset(&state, 0, sizeof(state));
    pci.vendor_id = V9X_PCI_VENDOR_S3;
    pci.device_id = V9X_PCI_DEVICE_VIRGE_DX;
    pci.revision = 1u;
    CHECK(v9x_s3_virge_probe(&state, &pci) == V9X_STATUS_OK);
    CHECK(state.initialized == V9X_TRUE);
    CHECK(state.resources_bound == V9X_FALSE);
    CHECK(state.capabilities == 0ul);

    request.width = 640u;
    request.height = 480u;
    request.bits_per_pixel = 8u;
    request.pitch_alignment = 8u;
    request.framebuffer_bytes = 1ul; /* The backend must use trusted state. */
    CHECK(v9x_s3_virge_validate_mode(&state, &request, &layout) ==
          V9X_STATUS_INVALID_STATE);

    bar.physical_base = 0xe0000000ul;
    bar.aperture_bytes = 64ul * 1024ul * 1024ul;
    bar.flags = V9X_PCI_BAR_MEMORY | V9X_PCI_BAR_PREFETCHABLE;
    CHECK(v9x_s3_virge_bind_framebuffer(&state,
                                        &bar,
                                        4ul * 1024ul * 1024ul,
                                        0ul) == V9X_STATUS_OK);
    CHECK(state.resources_bound == V9X_TRUE);
    CHECK(state.vram_bytes == 4ul * 1024ul * 1024ul);
    CHECK(state.capabilities == 0ul);
    CHECK(v9x_s3_virge_validate_mode(&state, &request, &layout) ==
          V9X_STATUS_OK);
    CHECK(layout.visible_bytes == 307200ul);

    CHECK(v9x_s3_virge_bind_framebuffer(&state, 0, 1ul, 0ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(state.resources_bound == V9X_FALSE);
    CHECK(state.framebuffer.physical_base == 0ul);

    CHECK(v9x_s3_virge_bind_framebuffer(&state,
                                        &bar,
                                        4ul * 1024ul * 1024ul,
                                        0ul) == V9X_STATUS_OK);

    bar.flags = V9X_PCI_BAR_IO;
    CHECK(v9x_s3_virge_bind_framebuffer(&state, &bar, 1ul, 0ul) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(state.resources_bound == V9X_FALSE);
    CHECK(state.vram_bytes == 0ul);
    CHECK(state.framebuffer.physical_base == 0ul);
    CHECK(state.capabilities == 0ul);

    pci.device_id = 0x5631u;
    CHECK(v9x_s3_virge_probe(&state, &pci) == V9X_STATUS_UNSUPPORTED);
    CHECK(state.initialized == V9X_FALSE);
    CHECK(state.resources_bound == V9X_FALSE);
    CHECK(state.capabilities == 0ul);
    CHECK(state.pci.vendor_id == 0u);
    CHECK(v9x_s3_virge_validate_mode(&state, &request, &layout) ==
          V9X_STATUS_INVALID_STATE);
}

static void test_s3_virge_clock_decode(void)
{
    struct v9x_clock_info clocks;

    /* 14.318 MHz * (65 + 2) / (18 + 2) / 1 = 47.965 MHz. */
    CHECK(v9x_s3_virge_decode_clock_pll(0x12u, 0x41u, &clocks) ==
          V9X_STATUS_OK);
    CHECK(clocks.memory_clock_khz == 47965ul);
    CHECK(clocks.core_clock_khz == clocks.memory_clock_khz);
    CHECK((clocks.flags & V9X_CLOCK_CORE_VALID) != 0u);
    CHECK((clocks.flags & V9X_CLOCK_MEMORY_VALID) != 0u);
    CHECK((clocks.flags & V9X_CLOCK_CORE_SHARED_MCLK) != 0u);

    CHECK(v9x_s3_virge_decode_clock_pll(0xffu, 0xffu, &clocks) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(clocks.flags == 0u);
    CHECK(v9x_s3_virge_decode_clock_pll(0u, 0u, 0) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

static void test_s3_virge_memory_decode(void)
{
    v9x_u32 bytes;

    /* CR36 bits 7:5 carry the installed-memory code. The values below are the
     * ones the Trio32/64 and ViRGE/DX actually emit; the low bits are chip
     * configuration and must be ignored. */
    CHECK(v9x_s3_virge_decode_memory_size(0x00u, &bytes) == V9X_STATUS_OK);
    CHECK(bytes == 4ul * 1024ul * 1024ul);
    /* 86Box builds a 4 MiB ViRGE/DX CR36 as 2 | (0 << 2) | (1 << 4). */
    CHECK(v9x_s3_virge_decode_memory_size(0x12u, &bytes) == V9X_STATUS_OK);
    CHECK(bytes == 4ul * 1024ul * 1024ul);
    CHECK(v9x_s3_virge_decode_memory_size(0x60u, &bytes) == V9X_STATUS_OK);
    CHECK(bytes == 8ul * 1024ul * 1024ul);
    CHECK(v9x_s3_virge_decode_memory_size(0x92u, &bytes) == V9X_STATUS_OK);
    CHECK(bytes == 2ul * 1024ul * 1024ul);
    CHECK(v9x_s3_virge_decode_memory_size(0xc0u, &bytes) == V9X_STATUS_OK);
    CHECK(bytes == 1ul * 1024ul * 1024ul);
    CHECK(v9x_s3_virge_decode_memory_size(0xe0u, &bytes) == V9X_STATUS_OK);
    CHECK(bytes == 512ul * 1024ul);

    /* Codes 1, 2 and 5 belong to other S3 parts and must not be guessed. */
    CHECK(v9x_s3_virge_decode_memory_size(0x20u, &bytes) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(bytes == 0ul);
    CHECK(v9x_s3_virge_decode_memory_size(0x40u, &bytes) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(v9x_s3_virge_decode_memory_size(0xa0u, &bytes) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(v9x_s3_virge_decode_memory_size(0u, 0) ==
          V9X_STATUS_INVALID_ARGUMENT);

    /* CR2F bit 6 is the Trio64V+. 40h is 86Box, 53h is the Diamond card.
     * 50h has the bit too: the name follows the data book's bit, not
     * which revisions S3's INF happened to list. 3Fh is the widest value
     * without it. */
    CHECK(strcmp(v9x_s3_trio64_adapter_name(0x00u),
                 "S3 Trio32/64 86C764") == 0);
    CHECK(strcmp(v9x_s3_trio64_adapter_name(0x3Fu),
                 "S3 Trio32/64 86C764") == 0);
    CHECK(strcmp(v9x_s3_trio64_adapter_name(0x40u),
                 "S3 Trio64V+ 86C765") == 0);
    CHECK(strcmp(v9x_s3_trio64_adapter_name(0x53u),
                 "S3 Trio64V+ 86C765") == 0);
    CHECK(strcmp(v9x_s3_trio64_adapter_name(0x50u),
                 "S3 Trio64V+ 86C765") == 0);
    CHECK(strcmp(v9x_s3_trio64_adapter_name(0x60u),
                 "S3 Trio64V+ 86C765") == 0);
}

static void test_backend_registry_and_millennium(void)
{
    struct v9x_backend_state state;
    struct v9x_pci_identity pci;
    struct v9x_pci_bar_resource bar;
    struct v9x_mode_request request;
    struct v9x_mode_layout layout;
    const struct v9x_backend_ops *ops;

    memset(&state, 0, sizeof(state));
    pci.vendor_id = V9X_PCI_VENDOR_MATROX_MGA;
    pci.device_id = V9X_PCI_DEVICE_MGA2164W;
    pci.revision = 0u;
    ops = v9x_backend_for_pci(&pci);
    CHECK(ops == v9x_matrox_mga_backend());
    CHECK(ops->probe(&state, &pci) == V9X_STATUS_OK);
    CHECK(state.initialized == V9X_TRUE);
    CHECK(state.pci.vendor_id == 0x102bu);
    CHECK(state.pci.device_id == 0x051bu);

    bar.physical_base = 0xe0000000ul;
    bar.aperture_bytes = 16ul * 1024ul * 1024ul;
    bar.flags = V9X_PCI_BAR_MEMORY | V9X_PCI_BAR_PREFETCHABLE;
    CHECK(ops->bind_framebuffer(&state, &bar, 8ul * 1024ul * 1024ul, 0ul) ==
          V9X_STATUS_OK);
    CHECK(state.vram_bytes == 8ul * 1024ul * 1024ul);
    CHECK(state.capabilities == 0ul);

    request.width = 1024u;
    request.height = 768u;
    request.bits_per_pixel = 16u;
    request.pitch_alignment = 8u;
    request.framebuffer_bytes = 1ul;
    CHECK(ops->validate_mode(&state, &request, &layout) == V9X_STATUS_OK);
    CHECK(layout.pitch_bytes == 2048ul);

    /* Both Millennium generations take the one family's backend. */
    pci.device_id = V9X_PCI_DEVICE_MGA2064W;
    CHECK(v9x_backend_for_pci(&pci) == v9x_matrox_mga_backend());
    CHECK(v9x_matrox_mga_probe(&state, &pci) == V9X_STATUS_OK);
    CHECK(state.pci.device_id == 0x0519u);

    /* The Mystique joins the same family. */
    pci.device_id = V9X_PCI_DEVICE_MYSTIQUE;
    CHECK(v9x_backend_for_pci(&pci) == v9x_matrox_mga_backend());
    CHECK(v9x_matrox_mga_probe(&state, &pci) == V9X_STATUS_OK);
    CHECK(state.pci.device_id == 0x051au);

    pci.device_id = 0x0520u; /* G200 PCI: not this family. */
    CHECK(v9x_backend_for_pci(&pci) == 0);
    CHECK(v9x_matrox_mga_probe(&state, &pci) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(state.initialized == V9X_FALSE);

    pci.vendor_id = V9X_PCI_VENDOR_S3;
    pci.device_id = V9X_PCI_DEVICE_VIRGE_DX;
    CHECK(v9x_backend_for_pci(&pci) == v9x_s3_virge_backend());
    CHECK(v9x_backend_for_pci(0) == 0);
}

static void test_components_and_log(void)
{
    struct capture_sink sink;
    struct v9x_logger logger;
    struct v9x_backend_state backend;
    struct v9x_component_state display;
    struct v9x_component_state minivdd;

    memset(&sink, 0, sizeof(sink));
    memset(&backend, 0, sizeof(backend));
    memset(&display, 0, sizeof(display));
    memset(&minivdd, 0, sizeof(minivdd));
    v9x_log_init(&logger, capture_log, &sink);

    CHECK(v9x_display16_start(&display, &logger, &backend) == V9X_STATUS_OK);
    CHECK(v9x_display16_start(&display, &logger, &backend) ==
          V9X_STATUS_INVALID_STATE);
    CHECK(v9x_minivdd32_start(&minivdd, &logger, &backend) == V9X_STATUS_OK);
    CHECK(v9x_display16_stop(&display) == V9X_STATUS_OK);
    CHECK(v9x_minivdd32_stop(&minivdd) == V9X_STATUS_OK);

    CHECK(sink.count == 4u);
    CHECK(sink.records[0].magic == V9X_LOG_MAGIC);
    CHECK(sink.records[0].size == 32u);
    CHECK(sink.records[0].sequence == 0ul);
    CHECK(sink.records[1].sequence == 1ul);
    CHECK(sink.records[0].argument0 == V9X_COMPONENT_DISPLAY16);
    CHECK(sink.records[1].argument0 == V9X_COMPONENT_MINIVDD32);
}

static void append_char(char *buffer, unsigned int capacity,
                        unsigned int *at, char value)
{
    if (*at < capacity) {
        buffer[(*at)++] = value;
    }
}

static void append_decimal(char *buffer, unsigned int capacity,
                           unsigned int *at, unsigned int value)
{
    char digits[12];
    unsigned int count = 0u;

    do {
        digits[count++] = (char)('0' + (value % 10u));
        value /= 10u;
    } while (value != 0u && count < sizeof(digits));
    while (count-- != 0u) {
        append_char(buffer, capacity, at, digits[count]);
    }
}

static void test_build_identity(void)
{
    const struct v9x_build_identity *identity = v9x_get_build_identity();
    char expected[32];
    unsigned int at;

    CHECK(identity != 0);
    CHECK(identity->major == V9X_VERSION_MAJOR);
    CHECK(identity->minor == V9X_VERSION_MINOR);
    CHECK(identity->patch == V9X_VERSION_PATCH);
    CHECK(identity->build_id != 0);
    CHECK(identity->build_id[0] != '\0');

    /*
     * The numbers and the string are separate defines, and the build scripts
     * read only the string while the driver reports only the numbers. Nothing
     * else would notice them drifting apart, so this composes one from the
     * other.
     *
     * Built by hand rather than with sprintf: this suite is also compiled by
     * MSVC at /W4 /WX, which rejects sprintf outright.
     */
    at = 0u;
    append_decimal(expected, sizeof(expected), &at, V9X_VERSION_MAJOR);
    append_char(expected, sizeof(expected), &at, '.');
    append_decimal(expected, sizeof(expected), &at, V9X_VERSION_MINOR);
    append_char(expected, sizeof(expected), &at, '.');
    append_decimal(expected, sizeof(expected), &at, V9X_VERSION_PATCH);
    append_char(expected, sizeof(expected), &at, '\0');
    CHECK(strcmp(expected, V9X_VERSION_STRING) == 0);
}


/*
 * --emit-intel-3d-stream: print the Phase 4 and Phase 5 streams and their
 * CRCs, from the COMPILED BUILDERS.
 *
 * This exists so scripts\gen-intel-3d-stream.ps1 has a source of truth that is
 * the same code the driver runs, rather than a fourth PowerShell
 * reimplementation. The layout move at step 2 found three hand-maintained
 * copies of one CRC stale at once; this is what stops that recurring.
 *
 * Output is deliberately flat and machine-readable - one KEY=VALUE per line,
 * hex without a prefix - so the renderer does no parsing worth the name.
 */
static void emit_dword_table(const char *prefix, v9x_u32 base,
                             const v9x_u32 *stream,
                             v9x_u32 count)
{
    v9x_u32 index;
    for (index = 0ul; index < count; ++index) {
        printf("%s%04X=%08lX\n", prefix,
               (unsigned int)(base + index),
               (unsigned long)stream[index]);
    }
}


/*
 * The software reference for Phase 5's triangle.
 *
 * src\display32\d3d\d3d_raster.c is the CPU rasteriser this project already
 * has, already host-tested, and already sampling at (x + 0.5, y + 0.5) - which
 * is the same pixel-centre convention the hardware's DSTORG half-pixel bias
 * selects (docs\decisions\2026-09-14-intel-gen3-3d-packet-audit.md section 4).
 * That correspondence is why a software reference can agree with this hardware
 * at all, and it is the reason to use this rasteriser rather than write a
 * fourth point-in-triangle test.
 *
 * It runs HOST-SIDE ONLY. Nothing here goes near the netbook: the driver
 * reports what the GPU produced and this says what it should have been, and
 * the comparison happens in the validator where a disagreement is cheap.
 *
 * The comparison is REPORTED, not failed, until a golden is promoted - the
 * plan is explicit about that, and so is the validator. A one-pixel band along
 * the edges is licensed to differ, because the audit did not establish the
 * hardware's fill rule and this rasteriser's is its own.
 */
static void emit_intel_3d_reference(void)
{
    static v9x_u16 pixels[V9X_I9XX_TARGET_WIDTH * V9X_I9XX_TARGET_HEIGHT];
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_VERTEX vertices[3];
    v9x_u32 index;
    v9x_u32 row;
    v9x_u32 column;
    v9x_u16 software_color;
    v9x_u16 intel_color;

    /* The fill first, exactly as the sequencer fills before drawing. */
    for (index = 0ul;
         index < V9X_I9XX_TARGET_WIDTH * V9X_I9XX_TARGET_HEIGHT; ++index) {
        pixels[index] = (v9x_u16)V9X_I9XX_FILL_RGB565;
    }

    target.pixels = pixels;
    target.pitch = V9X_I9XX_TARGET_PITCH;
    target.width = V9X_I9XX_TARGET_WIDTH;
    target.height = V9X_I9XX_TARGET_HEIGHT;
    target.format = V9X_D3D_RASTER_PIXFMT_RGB565;
    target.clip_left = 0ul;
    target.clip_top = 0ul;
    target.clip_right = target.width;
    target.clip_bottom = target.height;
    target.write_red = 1ul;
    target.write_green = 1ul;
    target.write_blue = 1ul;

    for (index = 0ul; index < 3ul; ++index) {
        vertices[index].z = 0;
        vertices[index].u = 0;
        vertices[index].v = 0;
        /* The same colour at every vertex, which is what makes flat versus
         * smooth shading moot on the hardware and makes the interpolator
         * here produce a flat fill rather than a gradient. */
        /*
         * Derived from V9X_I9XX_TRI_COLOR_BGRA, never typed. These were
         * literal 0xf8/0x64/0x28 until 2026-09-15, so changing the
         * triangle colour left the generated reference describing the
         * old one - the same defect as the packet offsets, a value
         * hand-copied from its source and then not following it.
         */
        vertices[index].red =
            (v9x_u8)((V9X_I9XX_TRI_COLOR_BGRA >> 16) & 0xfful);
        vertices[index].green =
            (v9x_u8)((V9X_I9XX_TRI_COLOR_BGRA >> 8) & 0xfful);
        vertices[index].blue =
            (v9x_u8)(V9X_I9XX_TRI_COLOR_BGRA & 0xfful);
        vertices[index].alpha = 0xff;
        vertices[index].q = V9X_D3D_RASTER_Q_ONE;
        vertices[index].fog = 255l;
    }
    /*
     * The rasteriser takes SUBPIXEL coordinates - four fractional bits, so
     * sixteen units per pixel. Passing whole pixels draws the triangle at
     * one sixteenth scale in the corner, which is what happened first and
     * which every probe then missed. The hardware takes floats in whole
     * pixels; this is the one place the two conventions differ, so the
     * shift is explicit rather than folded into the constants.
     */
    vertices[0].x = V9X_I9XX_TRI_X0 << V9X_D3D_RASTER_SUBPIXEL_BITS;
    vertices[0].y = V9X_I9XX_TRI_Y0 << V9X_D3D_RASTER_SUBPIXEL_BITS;
    vertices[1].x = V9X_I9XX_TRI_X1 << V9X_D3D_RASTER_SUBPIXEL_BITS;
    vertices[1].y = V9X_I9XX_TRI_Y1 << V9X_D3D_RASTER_SUBPIXEL_BITS;
    vertices[2].x = V9X_I9XX_TRI_X2 << V9X_D3D_RASTER_SUBPIXEL_BITS;
    vertices[2].y = V9X_I9XX_TRI_Y2 << V9X_D3D_RASTER_SUBPIXEL_BITS;

    if (v9x_d3d_raster_triangle(&target, 0, 0, 0, 0, 0, vertices) == 0) {
        printf("REFERROR=raster\n");
        return;
    }

    software_color = v9x_d3d_raster_rgb565(
        (v9x_u8)((V9X_I9XX_TRI_COLOR_BGRA >> 16) & 0xfful),
        (v9x_u8)((V9X_I9XX_TRI_COLOR_BGRA >> 8) & 0xfful),
        (v9x_u8)(V9X_I9XX_TRI_COLOR_BGRA & 0xfful));
    intel_color = v9x_i9xx_rgb565_round(
        (V9X_I9XX_TRI_COLOR_BGRA >> 16) & 0xfful,
        (V9X_I9XX_TRI_COLOR_BGRA >> 8) & 0xfful,
        V9X_I9XX_TRI_COLOR_BGRA & 0xfful);

    printf("REFFILL=%08lX\n", (unsigned long)V9X_I9XX_FILL_RGB565);
    printf("REFCOLOR=%08lX\n", (unsigned long)software_color);
    /*
     * What this chip is measured to store for the same triangle
     * colour. Both are published, so a capture that differs from the
     * software rasteriser can be told apart from one that differs from
     * the hardware - the first is the known and documented conversion
     * difference, the second is a regression.
     */
    printf("REFICOLOR=%08lX\n", (unsigned long)intel_color);

    /*
     * The fourteen named probes the capture reports, at the same coordinates
     * intel_3d16.c samples. Emitted as the 16-bit pixel the reference produced,
     * so the validator compares like with like rather than re-deriving
     * "inside" from geometry.
     */
    for (index = 0ul; index < 14ul; ++index) {
        static const v9x_u16 probe_x[14] = {
            320u, 175u, 465u, 320u, 320u, 250u, 390u,
            0u, 639u, 0u, 639u, 320u, 40u, 600u
        };
        static const v9x_u16 probe_y[14] = {
            213u, 128u, 128u, 385u, 130u, 250u, 250u,
            0u, 0u, 479u, 479u, 40u, 400u, 400u
        };
        v9x_u16 pixel = pixels[(v9x_u32)probe_y[index] *
                               V9X_I9XX_TARGET_WIDTH +
                               (v9x_u32)probe_x[index]];

        printf("REFPX%04X=%08lX\n", (unsigned int)index,
               (unsigned long)pixel);
        /*
         * The same probe under the conversion the Intel colour backend
         * was measured to use. COVERAGE comes from the rasteriser and
         * only the colour is substituted: the two disagree about how a
         * byte becomes a 565 level, not about which pixels the triangle
         * covers, and re-deciding "inside" here from geometry would be
         * a second rasteriser to get wrong.
         *
         * The fill needs no conversion - V9X_I9XX_FILL_RGB565 is already
         * a 565 value and is handed to the blitter as one - so an
         * outside probe passes through unchanged and the two references
         * agree there.
         */
        printf("REFIPX%04X=%08lX\n", (unsigned int)index,
               (unsigned long)(pixel == software_color ?
                               intel_color : pixel));
    }

    /* Row checksums, folded exactly as the sequencer folds them: one XOR of
     * every dword across the row. */
    for (row = 0ul; row < V9X_I9XX_TARGET_HEIGHT; ++row) {
        v9x_u32 crc = 0xfffffffful;
        for (column = 0ul; column < V9X_I9XX_TARGET_WIDTH; column += 2ul) {
            v9x_u32 pair =
                (v9x_u32)pixels[row * V9X_I9XX_TARGET_WIDTH + column] |
                ((v9x_u32)pixels[row * V9X_I9XX_TARGET_WIDTH + column + 1ul]
                 << 16);
            crc ^= pair;
        }
        printf("REFR%04X=%08lX\n", (unsigned int)row, (unsigned long)crc);
    }
}

/*
 * Every Phase 6 scene, in execution order.
 *
 * The scene table is the single source of truth for what a build draws, so
 * the mini-VDD tables, the arm CRCs and the validator all come from HERE
 * rather than from four hand-maintained copies - which is what Phase 4 had,
 * and three of them were stale.
 *
 * Probe coordinates and expectations are emitted with the streams because the
 * capture validator has to know what each scene was asking before it can say
 * whether the answer is a result or a regression.
 */
static int emit_intel_scenes(void)
{
    struct v9x_i9xx_scene scene;
    v9x_u32 stream[160];
    v9x_u32 written;
    v9x_u32 index;
    v9x_u32 probe;
    char prefix[16];

    printf("SCENECOUNT=%04X\n", (unsigned int)v9x_i9xx_scene_count());
    printf("SCENEAUTHORISED=%04X\n",
           (unsigned int)v9x_i9xx_scene_authorised_draws());
    printf("SCENECOMBINEDCRC=%08lX\n",
           (unsigned long)v9x_i9xx_scene_combined_crc());
    printf("SCENETOTALPROBES=%04X\n",
           (unsigned int)v9x_i9xx_scene_total_probes());
    /*
     * The four texture quadrant colours, for the capture validator.
     *
     * A probe expecting a quadrant is compared against one of these. Emitted
     * rather than written into the validator, which would be a second place
     * for four constants to drift from the blits that paint them.
     */
    for (index = 0ul; index < 4ul; ++index) {
        printf("TEXQ%04X=%04X\n", (unsigned int)index,
               (unsigned int)v9x_i9xx_texture_quadrant_color(index));
    }

    for (index = 0ul; index < v9x_i9xx_scene_count(); ++index) {
        if (v9x_i9xx_scene_at(index, &scene) != V9X_STATUS_OK) {
            printf("SCENEERROR=%04X\n", (unsigned int)index);
            return 1;
        }
        written = 0ul;
        if (v9x_i9xx_build_scene_stream(&scene, stream, 160ul, &written) !=
                V9X_STATUS_OK) {
            printf("SCENEERROR=%04X\n", (unsigned int)index);
            return 1;
        }
        printf("SC%04XID=%04X\n", (unsigned int)index,
               (unsigned int)scene.id);
        printf("SC%04XCOUNT=%04X\n", (unsigned int)index,
               (unsigned int)written);
        printf("SC%04XCRC=%08lX\n", (unsigned int)index,
               (unsigned long)v9x_i9xx_scene_crc(index));
        printf("SC%04XTRIS=%04X\n", (unsigned int)index,
               (unsigned int)scene.triangle_count);
        /* WHAT the scene is. The validator derives from it which scenes owe a
         * texture-guard reading and which must not carry one, and which probe
         * expectations are open questions rather than regressions. */
        printf("SC%04XKIND=%04X\n", (unsigned int)index,
               (unsigned int)scene.kind);
        /*
         * Each triangle's colour as this chip is MEASURED to store it. The
         * validator needs it to compare a probe that expected a triangle
         * against what the probe read; without it those probes were parsed
         * and never checked, which is the same defect as not reading them.
         */
        for (probe = 0ul; probe < scene.triangle_count; ++probe) {
            printf("SC%04XT%04XCOLOR=%04X\n", (unsigned int)index,
                   (unsigned int)probe,
                   (unsigned int)v9x_i9xx_rgb565_round(
                       (scene.triangles[probe].color >> 16) & 0xfful,
                       (scene.triangles[probe].color >> 8) & 0xfful,
                       scene.triangles[probe].color & 0xfful));
            /* Whether that 565 value has been OBSERVED on this chip or is
             * a prediction the boot exists to test. The validator fails on
             * the first and reports the second. */
            printf("SC%04XT%04XMEASURED=%04X\n", (unsigned int)index,
                   (unsigned int)probe,
                   (unsigned int)scene.triangles[probe].color_measured);
        }
        printf("SC%04XPROBES=%04X\n", (unsigned int)index,
               (unsigned int)scene.probe_count);
        printf("SC%04XPRIM=%04X\n", (unsigned int)index,
               (unsigned int)v9x_i9xx_scene_primitive_offset(&scene));
        for (probe = 0ul; probe < scene.probe_count; ++probe) {
            printf("SC%04XP%04XNAME=%s\n", (unsigned int)index,
                   (unsigned int)probe, scene.probes[probe].name);
            printf("SC%04XP%04XX=%04X\n", (unsigned int)index,
                   (unsigned int)probe, (unsigned int)scene.probes[probe].x);
            printf("SC%04XP%04XY=%04X\n", (unsigned int)index,
                   (unsigned int)probe, (unsigned int)scene.probes[probe].y);
            printf("SC%04XP%04XEXPECT=%04X\n", (unsigned int)index,
                   (unsigned int)probe,
                   (unsigned int)scene.probes[probe].expect);
        }
        sprintf(prefix, "SC%04X", (unsigned int)index);
        emit_dword_table(prefix, 0ul, stream, written);
    }
    return 0;
}

static int emit_intel_3d_stream(void)
{
    struct v9x_i9xx_sandbox_layout layout;
    struct v9x_i9xx_phase5_parameters parameters;
    v9x_u32 phase5[160];
    v9x_u32 probe[2];
    v9x_u32 blt[8];
    v9x_u32 written = 0ul;
    v9x_u32 phase4_crc;
    v9x_u32 phase5_crc;

    if (v9x_i9xx_sandbox_calculate(0x007b0000ul, 0x7f800000ul, &layout) !=
            V9X_STATUS_OK) {
        printf("ERROR=layout\n");
        return 1;
    }
    v9x_i9xx_phase5_parameters(&parameters);

    /* Phase 4's stream, so its revised constants are generated from its own
     * compiled builder rather than re-typed after the layout move. */
    if (v9x_i9xx_build_mi_probe(probe, 2ul, &written) != V9X_STATUS_OK ||
        written != 2ul) {
        printf("ERROR=probe\n");
        return 1;
    }
    if (v9x_i9xx_build_color_blt(
            layout.scratch_offset + 0x100ul, 8u, 8u, 32u, 0x55aa33ccul,
            layout.scratch_offset, layout.scratch_bytes,
            blt, 6ul, &written) != V9X_STATUS_OK || written != 6ul) {
        printf("ERROR=blt\n");
        return 1;
    }
    blt[6] = V9X_I9XX_MI_FLUSH;
    blt[7] = V9X_I9XX_MI_NOOP;
    phase4_crc = v9x_i9xx_phase4_execution_crc(probe, blt);

    if (v9x_i9xx_build_phase5_stream(phase5, 160ul, &written) !=
            V9X_STATUS_OK) {
        printf("ERROR=phase5\n");
        return 1;
    }
    phase5_crc = v9x_i9xx_phase5_execution_crc();

    printf("SCHEMA=1\n");
    printf("RESERVEOFFSET=%08lX\n", (unsigned long)layout.reserve_offset);
    printf("RINGSTART=%08lX\n", (unsigned long)layout.ring_offset);
    printf("SCRATCHOFFSET=%08lX\n", (unsigned long)layout.scratch_offset);
    printf("TARGETOFFSET=%08lX\n", (unsigned long)layout.target_offset);
    printf("TARGETPITCH=%08lX\n", (unsigned long)layout.target_pitch);
    printf("TARGETBYTES=%08lX\n", (unsigned long)layout.target_bytes);
    printf("GUARDUPPER=%08lX\n", (unsigned long)layout.guard_upper_offset);
    printf("FILLWORD=%08lX\n", (unsigned long)parameters.fill_word);
    printf("TRICOLOR=%08lX\n", (unsigned long)parameters.triangle_color);
    printf("P4COUNT=%04X\n", 10u);
    emit_dword_table("P4", 0ul, probe, 2ul);
    emit_dword_table("P4", 2ul, blt, 8ul);
    /*
     * Two Phase 4 CRCs, because they cover different things. The PACKET
     * CRC is over the ten staged dwords and is recomputable from the
     * table, which is what lets check-tree verify the generated file with
     * no compiler. The EXECUTION CRC additionally covers the full-ring
     * NOOP wrap the mini-VDD submits between the probes, so it cannot be
     * derived from the table at all - only the compiled builder knows it.
     */
    {
        v9x_u32 packet[10];
        v9x_u32 copy;
        for (copy = 0ul; copy < 2ul; ++copy) { packet[copy] = probe[copy]; }
        for (copy = 0ul; copy < 8ul; ++copy) {
            packet[copy + 2ul] = blt[copy];
        }
        printf("P4PACKETCRC=%08lX\n",
               (unsigned long)v9x_i9xx_crc32_dwords(packet, 10ul));
    }
    printf("P4CRC=%08lX\n", (unsigned long)phase4_crc);
    printf("P5COUNT=%04X\n", (unsigned int)written);
    emit_dword_table("P5", 0ul, phase5, written);
    printf("P5CRC=%08lX\n", (unsigned long)phase5_crc);
    /* The dword the _3DPRIMITIVE starts at. The executor stops between its
     * two submissions exactly here. */
    /* The one computation, not a fourth copy of the sum. */
    printf("P5PRIM=%04X\n",
           (unsigned int)v9x_i9xx_phase5_primitive_offset());
    printf("COMBINEDCRC=%08lX\n",
           (unsigned long)v9x_i9xx_combined_arm_crc(phase4_crc, phase5_crc));
    /*
     * What a Phase 6 arm token must carry: the Phase 4 replay and every
     * scene in execution order, combined exactly as the Phase 5 token
     * combines the replay and its single draw. Emitted rather than left for
     * the packaging script to compute, so the armer and the driver cannot
     * derive it independently and disagree.
     */
    printf("SCENEARMCRC=%08lX\n",
           (unsigned long)v9x_i9xx_combined_arm_crc(
               v9x_i9xx_phase4_execution_crc(probe, blt),
               v9x_i9xx_scene_combined_crc()));
    emit_intel_3d_reference();
    return emit_intel_scenes();
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--emit-intel-3d-stream") == 0) {
        return emit_intel_3d_stream();
    }
    (void)argc;
    (void)argv;
    test_mode_layout();
    test_mode_layout_rejects_bad_arguments();
    test_mode_layout_overflow();
    test_mode_layout_properties();
    test_framebuffer_resource_validation();
    test_framebuffer_resource_properties();
    test_probe_is_strict();
    test_s3_virge_clock_decode();
    test_s3_virge_memory_decode();
    test_backend_registry_and_millennium();
    test_components_and_log();
    test_build_identity();
    failures += v9x_run_family_matrix_tests();
    failures += v9x_run_hw16_mode_tests();
    failures += v9x_run_vbe_parse_tests();
    failures += v9x_run_vbe_modes_tests();
    failures += v9x_run_vbe_cache_tests();
    failures += v9x_run_edid_tests();
    failures += v9x_run_display_audio_tests();
    failures += v9x_run_dcn21_audio_tests();
    failures += v9x_run_psp12_tests();
    failures += v9x_run_gfxhub9_tests();
    failures += v9x_run_sdma41_tests();
    failures += v9x_run_gfx9_cp_tests();
    failures += v9x_run_dcn21_scanout_tests();
    failures += v9x_run_dcn21_palette_tests();
    failures += v9x_run_dce_cursor_tests();
    failures += v9x_run_cezanne_palette_tests();
    failures += v9x_run_dcn21_overlay_tests();
    failures += v9x_run_gfx9_zorder_tests();
    failures += v9x_run_gfx9_standard_tests();
    failures += v9x_run_atom_ddc_tests();
    failures += v9x_run_vbios_panel_tests();
    failures += v9x_run_atom_vesa_tests();
    failures += v9x_run_image_fit_tests();
    failures += v9x_run_mtrr_tests();
    failures += v9x_run_pat_tests();
    failures += v9x_run_heap_alias_tests();
    failures += v9x_run_update_proto_tests();
    failures += v9x_run_crypto_tests();
    failures += v9x_run_update_release_tests();
    failures += v9x_run_inflate_tests();
    failures += v9x_run_update_inf_tests();
    failures += v9x_run_pe_export_tests();
    failures += v9x_run_pe_import_tests();
    failures += v9x_run_gl_dispatch_tests();
    failures += v9x_run_d3dmode_tests();
    failures += v9x_run_vsync_tests();
    failures += v9x_run_mode_trap_tests();
    failures += v9x_run_native_size_tests();
    failures += v9x_run_texfmt_tests();
    failures += v9x_run_avivo_lut_tests();
    failures += v9x_run_flip_cursor_tests();
    failures += v9x_run_window_fit_tests();
    failures += v9x_run_shadow_tests();
    failures += v9x_run_convert16_tests();
    failures += v9x_run_vbe_crtc_tests();
#ifdef __WATCOMC__
    failures += v9x_run_d3d_zfixed_tests();
#else
    puts("SKIP: ViRGE x87 depth conversion (requires Open Watcom)");
#endif
    failures += v9x_run_d3d_raster_tests();
    failures += v9x_run_d3d_share_heap_tests();
    failures += v9x_run_d3d_soft_queue_tests();
    failures += v9x_run_soft_census_tests();
    failures += v9x_run_r3d_cull_tests();
    failures += v9x_run_r3d_clip_tests();
    failures += v9x_run_r3d_line_tests();
    failures += v9x_run_r3d_clear_tests();
    failures += v9x_run_r3d_runs_tests();
    failures += v9x_run_r3d_records_tests();
    failures += v9x_run_r3d_validate_tests();
    failures += v9x_run_r3d_tnl_tests();
    failures += v9x_run_gl_state_tests();
    failures += v9x_run_gl_matrix_tests();
    failures += v9x_run_gl_prim_tests();
    failures += v9x_run_gl_texture_tests();
    failures += v9x_run_gl_get_tests();
    failures += v9x_run_gl_pixels_tests();
    failures += v9x_run_gl_varray_tests();
    failures += v9x_run_gl_attrib_tests();
    failures += v9x_run_gl_light_tests();
    failures += v9x_run_gl_texgen_tests();
    failures += v9x_run_gl_combine_tests();
    failures += v9x_run_gl_dlist_tests();
    failures += v9x_run_glide_vertex_tests();
    failures += v9x_run_glide_texture_tests();
    failures += v9x_run_glide_state_tests();
    failures += v9x_run_startup_logo_tests();
    failures += v9x_run_glide3_layout_tests();
    failures += v9x_run_cif_vertex_tests();
    failures += v9x_run_cif_state_tests();
    failures += v9x_run_cif_texture_tests();
    failures += v9x_run_d3d_state_tests();
    failures += v9x_run_d3d_fog_tests();
    failures += v9x_run_d3d_dp2_tests();
    failures += v9x_run_d3d_dp2_dx8_tests();
    failures += v9x_run_d3d_caps8_tests();
    failures += v9x_run_d3d_caps9_tests();
    failures += v9x_run_d3d_dp2_dx9_tests();
    failures += v9x_run_d3d_shader9_tests();
    failures += v9x_run_d3d_sm_math_tests();
    failures += v9x_run_d3d_shader9_ref_tests();
    failures += v9x_run_d3d_shader9_vs_ref_tests();
    failures += v9x_run_d3d_ps11_tests();
    failures += v9x_run_d3d_ps_tests();
    failures += v9x_run_d3d_ps9_tests();
    failures += v9x_run_d3d_handles_tests();
    failures += v9x_run_d3d_texslot_tests();
    failures += v9x_run_d3d_sblock_tests();
    failures += v9x_run_vm_tests();
    failures += v9x_run_svga3d_cmd_tests();
    failures += v9x_run_d3d_svga_map_tests();
    failures += v9x_run_d3d_svga_ps_tests();
    failures += v9x_run_d3d_tnl_tests();
    failures += v9x_run_d3d_vp_tests();
    failures += v9x_run_d3d_vbpool_tests();
    failures += v9x_run_vi_fetch_tests();
    failures += v9x_run_vi_vsfetch_tests();
    failures += v9x_run_vi_vs_tests();
    failures += v9x_run_d3d_ffvs_tests();
    failures += v9x_run_d3d_select_tests();
    failures += v9x_run_d3d_mach64_map_tests();
    failures += v9x_run_d3d_sis6326_map_tests();
    failures += v9x_run_d3d_tdfx_map_tests();
    failures += v9x_run_d3d_hsw_map_tests();
    failures += v9x_run_d3d_mga_map_tests();
    failures += v9x_run_donewait_tests();
    failures += v9x_run_stallwait_tests();
    failures += v9x_run_drawnote_tests();
    failures += v9x_run_trace_fold_tests();
    failures += v9x_run_diag_log_tests();
    failures += v9x_run_diag_identity_tests();
    failures += v9x_run_i9xx_cover_tests();
    failures += v9x_run_i9xx_depth_tests();
    failures += v9x_run_i9xx_wm_tests();
    failures += v9x_run_surface_range_tests();
    failures += v9x_run_i9xx_pool_tests();
    failures += v9x_run_i9xx_vbuf_tests();
    failures += v9x_run_i9xx_dx9_tests();
    failures += v9x_run_frame_grab_tests();
    failures += v9x_run_blt_key_tests();
    failures += v9x_run_blt_mask_tests();
    failures += v9x_run_blt_present_tests();
    failures += v9x_run_i9xx_mmio_tests();
    failures += v9x_run_i9xx_gtt_tests();
    failures += v9x_run_intel_hsw_tests();
    failures += v9x_run_intel_hsw_eu_tests();
    failures += v9x_run_intel_hsw_vs_tests();
    failures += v9x_run_intel_hsw_vs11_tests();
    failures += v9x_run_intel_hsw_ps11_tests();
    failures += v9x_run_intel_hsw_ps20_tests();
    failures += v9x_run_intel_hsw_3d_tests();
    failures += v9x_run_intel_snb_3d_tests();
    failures += v9x_run_intel_hsw_pipe_tests();
    failures += v9x_run_intel_hsw_fetch_tests();
    failures += v9x_run_d3d_cut_tests();
    failures += v9x_run_d3d_vs9_funcs_tests();
    failures += v9x_run_d3d_query_tests();
    failures += v9x_run_d3d_stretch_tests();
    failures += v9x_run_intel_hsw_display_tests();
    failures += v9x_run_panel_controls_tests();
    failures += v9x_run_intel_g4_tests();
    failures += v9x_run_i9xx_ring_tests();
    failures += v9x_run_i9xx_blt_tests();
    failures += v9x_run_i9xx_gdi_tests();
    failures += v9x_run_i9xx_cursor_tests();
    failures += v9x_run_i9xx_arm_tests();
    failures += v9x_run_i9xx_3d_tests();
    failures += v9x_run_i9xx_fs_tests();
    failures += v9x_run_i9xx_ps11_tests();
    failures += v9x_run_i9xx_ps20_tests();
    failures += v9x_run_i9xx_shader_tests();
    failures += v9x_run_mach64_engine_tests();
    failures += v9x_run_mach64_policy_tests();
    failures += v9x_run_mach64_draw_tests();
    failures += v9x_run_mach64_crtc_tests();
    failures += v9x_run_r128_crtc_tests();
    failures += v9x_run_rv280_crtc_tests();
    failures += v9x_run_rv280_3d_tests();
    failures += v9x_run_r128_ring_tests();
    failures += v9x_run_rage2_trap_tests();
    failures += v9x_run_rage2_setup_tests();
    failures += v9x_run_rage2_draw_tests();
    failures += v9x_run_sis6326_engine_tests();
    failures += v9x_run_sis6326_3d_tests();
    failures += v9x_run_mga_engine_tests();
    failures += v9x_run_mga_bars_tests();
    failures += v9x_run_mga_3d_tests();
    failures += v9x_run_mga_setup_tests();
    failures += v9x_run_vsa100_decode_tests();
    failures += v9x_run_tdfx_2d_tests();
    failures += v9x_run_tdfx_hwc_tests();
    failures += v9x_run_tdfx_3d_tests();
    failures += v9x_run_nv3_2d_tests();
    failures += v9x_run_nv34_2d_tests();
    failures += v9x_run_nv34_3d_tests();
    failures += v9x_run_nv3_3d_tests();
    failures += v9x_run_nv50_grctx_tests();
    failures += v9x_run_nv50_chan_tests();
    failures += v9x_run_ga102_chan_tests();
    failures += v9x_run_gf108_chan_tests();
    failures += v9x_run_gf108_gr_tests();
    failures += v9x_run_gf108_d3d_tests();
    failures += v9x_run_gf108_ps11_tests();
    failures += v9x_run_ga102_shader_tests();
    failures += v9x_run_ga102_3d_tests();
    failures += v9x_run_ga102_d3d_tests();
    failures += v9x_run_ga102_ps11_tests();
    failures += v9x_run_ga102_files_tests();
    failures += v9x_run_ga102_gr_tests();
    failures += v9x_run_ga102_start_tests();
    failures += v9x_run_nv50_init_tests();
    failures += v9x_run_nv50_clk_tests();
    failures += v9x_run_nv50_3d_tests();
    failures += v9x_run_nv50_shader_tests();
    failures += v9x_run_nv50_ps11_tests();
    failures += v9x_run_nv50_d3d_tests();
    failures += v9x_run_d3d_nv50_map_tests();
    failures += v9x_run_d3d_ga102_map_tests();
    failures += v9x_run_r128_2d_tests();
    failures += v9x_run_r128_3d_tests();
    failures += v9x_run_rs690_2d_tests();
    failures += v9x_run_rs690_3d_tests();
    failures += v9x_run_rs690_ring_tests();
    failures += v9x_run_r500_fp_tests();
    failures += v9x_run_rv515_3d_tests();
    failures += v9x_run_eg_dma_tests();
    failures += v9x_run_r6_dma_tests();
    failures += v9x_run_r6_3d_tests();
    failures += v9x_run_vi_sdma_tests();
    failures += v9x_run_carrizo_sclk_tests();
    failures += v9x_run_si_dma_tests();
    failures += v9x_run_atombios_tests();
    failures += v9x_run_si_gpu_tests();
    failures += v9x_run_cik_shader_tests();
    failures += v9x_run_cik_gpu_tests();
    failures += v9x_run_vi_3d_tests();
    failures += v9x_run_gcn_sim_tests();
    failures += v9x_run_vi_ps11_tests();
    failures += v9x_run_vi_ps20_tests();
    failures += v9x_run_eg_shader_tests();
    failures += v9x_run_ts_sim_tests();
    failures += v9x_run_ts_ps11_tests();
    failures += v9x_run_ts_ps20_tests();
    failures += v9x_run_ts_vs_tests();
    failures += v9x_run_ga102_ps20_tests();
    failures += v9x_run_gf108_ps20_tests();
    failures += v9x_run_gf108_tight_tests();
    failures += v9x_run_ga102_vs_tests();
    failures += v9x_run_gf108_vs_tests();
    failures += v9x_run_gf108_clk_tests();
    failures += v9x_run_cm_shader_tests();
    failures += v9x_run_cm_3d_tests();
    failures += v9x_run_eg_3d_tests();
    failures += v9x_run_eg_ps11_draw_tests();
    failures += v9x_run_d3d_eg_map_tests();
    failures += v9x_run_d3d_r6_map_tests();
    failures += v9x_run_d3d_vi_map_tests();
    failures += v9x_run_d3d_r128_map_tests();
    failures += v9x_run_d3d_rs690_map_tests();
    failures += v9x_run_d3d_rv280_map_tests();
    failures += v9x_run_d3d_nv34_map_tests();
    failures += v9x_run_vram_probe_tests();

    if (failures != 0u) {
        printf("%u host test(s) failed\n", failures);
        return 1;
    }
    puts("Velocity9x host tests passed");
    return 0;
}
