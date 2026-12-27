/*
 * Velocity9x diagnostic file paths.
 *
 * Every diagnostic the driver or a tool leaves behind lands in one directory,
 * C:\V9XDIAG, instead of the sixteen-plus root files the first hardware run
 * collected (docs\issues\2026-08-27-netbook-gma950-findings.md item 3). One
 * header defines them all, included by the 16-bit driver, the 32-bit HAL, the
 * Win32 diagnostics and the DOS tools alike, so a file's writer and its
 * readers can never drift apart - settings_status.c alone reads five of these
 * back, and a reader left on the old path would silently report nothing.
 *
 * WritePrivateProfileString does not create directories and fails silently
 * into a missing one, so every writer must ensure the directory exists before
 * its first write:
 *
 *   - 16-bit driver: call V9xEnsureDiagDir() (runtime.asm, INT 21h AH=39h,
 *     guarded so it runs once).
 *   - 32-bit HAL and Win32 tools: CreateDirectoryA(V9X_DIAG_DIR, 0) and
 *     ignore ERROR_ALREADY_EXISTS.
 *   - DOS tools: INT 21h AH=39h, ignoring errors 3 and 5.
 *
 * No <windows.h>, no includes: string literals only, so this header is legal
 * everywhere from the wcc -mc driver to a real-mode DOS tool.
 *
 * How big each file the driver writes by default can get (audited
 * 2026-11-23 for the 1.0 plan's B12):
 *
 *   - Appended line by line, rolled over to <name>.OLD at 2 MiB by the rule
 *     in diag_log.h: V9XGL.LOG, V9XGLIDE.LOG, V9XGLD3.LOG, V9XCIF.LOG, and
 *     the HAL's V9XD7.LOG and V9XPS.LOG (also capped in lines per boot).
 *   - Keyed INIs written with WritePrivateProfileString (V9XBOOT.INI,
 *     V9XHW.INI, V9XMODES.INI, the INTEL*.TXT files and the rest): bounded
 *     by their key sets.
 *   - Rewritten whole each time (CREATE_ALWAYS or _lcreat): V9XTRACE.INI,
 *     with its fault context appended once per flush; INTELEVT.TXT; the
 *     engines' single-record CP, DMA, clock and fault files; V9XFRAME.PPM.
 *   - A fixed set of names: V9XGRAB0.BMP to V9XGRAB9.BMP.
 *
 * The tools under tools\diag write only when run, and are not covered.
 *
 * SYSTEM.INI's DebugOutput=0 stops the ones nothing reads back:
 * velocity9x\debug_switch.h says which stay.
 */
#ifndef VELOCITY9X_DIAGPATHS_H
#define VELOCITY9X_DIAGPATHS_H

/* No trailing backslash: this is the spelling CreateDirectoryA and INT 21h
 * AH=39h want. V9X_DIAG_PATH supplies the separator. */
#define V9X_DIAG_DIR "C:\\V9XDIAG"

#define V9X_DIAG_PATH(name) V9X_DIAG_DIR "\\" name

/* 16-bit display driver. */
#define V9X_DIAG_BOOT_INI    V9X_DIAG_PATH("V9XBOOT.INI")   /* enable16.c, ddi.c */
#define V9X_DIAG_HW_INI      V9X_DIAG_PATH("V9XHW.INI")     /* ddi.c, gdi_accel.c */
#define V9X_DIAG_MODES_INI   V9X_DIAG_PATH("V9XMODES.INI")  /* modes16.c */
#define V9X_DIAG_DDHOOK_INI  V9X_DIAG_PATH("V9XDDH.INI")    /* dd16.c */
#define V9X_DIAG_ESC_INI     V9X_DIAG_PATH("V9XESC.INI")    /* dd16.c */
#define V9X_DIAG_INTELMM_TXT V9X_DIAG_PATH("INTELMM.TXT")   /* intel_diag16.c */
#define V9X_DIAG_INTELGTT_BIN V9X_DIAG_PATH("INTELGTT.BIN") /* intel_gtt16.c */
#define V9X_DIAG_INTELGTT_TXT V9X_DIAG_PATH("INTELGTT.TXT") /* intel_gtt16.c */
#define V9X_DIAG_INTELEVT_TXT V9X_DIAG_PATH("INTELEVT.TXT") /* intel_event16.c */
#define V9X_DIAG_INTELRNG_TXT V9X_DIAG_PATH("INTELRNG.TXT") /* intel_ring16.c */
/*
 * Phase 4 arm state. Deliberately not SYSTEM.INI: writing the file GDI is
 * reading in order to load this very driver stopped DriverInit returning on
 * the netbook (2026-09-13), and the driver has no evidence it can write
 * SYSTEM.INI at any point. It has written the diagnostic directory at every
 * load for weeks, so the one-shot transaction lives here instead.
 */
#define V9X_DIAG_INTELARM_TXT V9X_DIAG_PATH("INTELARM.TXT") /* intel_boot16.c, intel_exec16.c */
#define V9X_DIAG_INTEL3D0_TXT V9X_DIAG_PATH("INTEL3D0.TXT") /* intel_3d16.c */
/*
 * Write-combining's recovery switch: present, with any content, it stops
 * the MTRR write (Stage B, docs\plans\write-combining-stage-b.md decision
 * 1, option B). Written from DOS by V9X3D OFF or by RECOVER.TXT's one
 * line, or by the Advanced tab's Write combining box
 * (tools\diag\settings_propsheet.c); nothing in the driver writes it. Here for the reason INTELARM.TXT
 * is: the driver reads this directory at every load and never SYSTEM.INI.
 */
#define V9X_DIAG_NOWC_TXT    V9X_DIAG_PATH("NOWC.TXT")      /* enable16.c */
/* Present: the vbe screen shadow is not allocated and GDI draws to the frame
 * buffer, as before 0.46.0. For A/B runs and as a way out. */
#define V9X_DIAG_NOSHADOW_TXT V9X_DIAG_PATH("NOSHADOW.TXT") /* ddi.c */
/* Present: the vbe family takes the BIOS as having no 16 bpp mode and offers
 * converted ones (velocity9x\convert16.h), so that path can be tested on a
 * card that has them. */
#define V9X_DIAG_CONV16_TXT  V9X_DIAG_PATH("CONV16.TXT")    /* modes16.c */

/* Settings page DLL, run at logon by rundll32. */
#define V9X_DIAG_ENGINE_INI  V9X_DIAG_PATH("V9XENG.INI")    /* settings_engine.c */

/* 32-bit DirectDraw HAL. */
#define V9X_DIAG_TRACE_INI   V9X_DIAG_PATH("V9XTRACE.INI")  /* ddhal_core.c */
/* The G96's clocks at bring-up; the settings page reads it too. */
#define V9X_DIAG_NV50_CLOCK_INI V9X_DIAG_PATH("V9XN5CLK.INI") /* eng_nv50.c */
/* Haswell: the transcoder the scanout chose for pipe A and the registers it
 * chose from (docs\issues\2026-12-13-haswell-edp-flips-declined.md). */
#define V9X_DIAG_HSW_TRANSCODER_INI V9X_DIAG_PATH("V9XHSWTC.INI") /* hsw_scanout.c */

/* Win32 diagnostics (tools\diag). */
#define V9X_DIAG_DD_INI      V9X_DIAG_PATH("V9XDD.INI")     /* ddraw_probe_win32.c */
#define V9X_DIAG_SOFTBENCH_INI V9X_DIAG_PATH("V9XSOFT.INI") /* software_bench_win32.c */
#define V9X_DIAG_SNAP_INI    V9X_DIAG_PATH("V9XSNAP.INI")   /* d3d_trace_dump_win32.c */
/* One line: the snapshot file the last V9XTRACE run wrote. */
#define V9X_DIAG_SNAP_LATEST V9X_DIAG_PATH("V9XSNAL.TXT")   /* d3d_trace_dump_win32.c */
#define V9X_DIAG_BEAT_INI    V9X_DIAG_PATH("V9XBEAT.INI")   /* d3d_trace_dump_win32.c -beat */
/* One presented frame, as a binary PPM, written by the 32-bit HAL itself -
 * the dump tool cannot read video memory. Once per session: the counters
 * beside it are colour differences and only the image says what the scene
 * actually looks like. See i9xx_scanout.c. */
#define V9X_DIAG_FRAME_PPM   V9X_DIAG_PATH("V9XFRAME.PPM")  /* i9xx_scanout.c */
/* V9XGRAB0.BMP to V9XGRAB9.BMP; the digit is the character before ".BMP". */
#define V9X_DIAG_GRAB_BMP    V9X_DIAG_PATH("V9XGRAB0.BMP")  /* ddhal_core.c */
/* V9XZGRB0.BIN to V9XZGRB9.BIN beside each grab: the bound depth buffer's
 * bytes as the engine holds them, after a 32-byte header; the digit is the
 * character before ".BIN". */
#define V9X_DIAG_ZGRAB_BIN   V9X_DIAG_PATH("V9XZGRB0.BIN")  /* d3d_core.c */
/* V9XDRAW0.BIN to V9XDRAW9.BIN beside each grab: the DDI 8/9 draws of the
 * grabbed frame, one record each; the digit is the character before ".BIN". */
#define V9X_DIAG_DRAWLOG_BIN V9X_DIAG_PATH("V9XDRAW0.BIN")  /* d3d_core.c */
/* While a grab is armed: the first draw under each vertex shader. */
#define V9X_DIAG_VSLOG_BIN   V9X_DIAG_PATH("V9XVSLOG.BIN")  /* d3d_core.c */
/* The replacement is built here and moved over the one above only once it is
 * complete. Opening the real file with CREATE_ALWAYS truncated a good image
 * before the new one was known to be writable, so a failure part-way through
 * destroyed the capture its own metadata still described as valid. */
#define V9X_DIAG_FRAME_TMP   V9X_DIAG_PATH("V9XFRAME.TMP")  /* i9xx_scanout.c */
#define V9X_DIAG_MSW_INI     V9X_DIAG_PATH("V9XMSW.INI")    /* mode_switch_win32.c */
#define V9X_DIAG_PWR_INI     V9X_DIAG_PATH("V9XPWR.INI")    /* power_cycle_win32.c */
#define V9X_DIAG_PAL_INI     V9X_DIAG_PATH("V9XPAL.INI")    /* palette_smoke_win32.c */
#define V9X_DIAG_SURF_INI    V9X_DIAG_PATH("V9XSURF.INI")   /* surface_step_win32.c */
#define V9X_DIAG_WND_INI     V9X_DIAG_PATH("V9XWND.INI")    /* window_list_win32.c */
#define V9X_DIAG_VRAM_INI    V9X_DIAG_PATH("V9XVRAM.INI")   /* vram_walk_win32.c */
#define V9X_DIAG_DOSBOX_INI  V9X_DIAG_PATH("V9XDOSBX.INI")  /* dos_box_test_win32.c */
#define V9X_DIAG_MGA_INI     V9X_DIAG_PATH("V9XMGA.INI")    /* matrox_inventory / mmio_query */
#define V9X_DIAG_MGAMM_INI   V9X_DIAG_PATH("V9XMGAMM.INI")  /* matrox_mmio_query_win32.c */
#define V9X_DIAG_ATIMM_TXT   V9X_DIAG_PATH("ATIMM.TXT")     /* ati_mmio_fingerprint_win32.c */
#define V9X_DIAG_ATIIC_TXT   V9X_DIAG_PATH("ATIIC.TXT")     /* ati_rage_iic_probe_win32.c */
#define V9X_DIAG_ATIIC_ROM   V9X_DIAG_PATH("ATIIC.ROM")     /* ati_rage_iic_probe_win32.c */
#define V9X_DIAG_ATIRX_TXT   V9X_DIAG_PATH("ATIRX.TXT")     /* ati_rage2_scene_win32.c */
#define V9X_DIAG_SIS6326_TXT V9X_DIAG_PATH("SIS6326.TXT")   /* sis6326_probe_win32.c */
#define V9X_DIAG_SIS6326_ROM V9X_DIAG_PATH("SIS6326.ROM")   /* sis6326_probe_win32.c */
#define V9X_DIAG_SIS2D_TXT   V9X_DIAG_PATH("SIS2D.TXT")     /* sis6326_2d_win32.c */
#define V9X_DIAG_VSA100_TXT  V9X_DIAG_PATH("VSA100.TXT")    /* vsa100_probe_win32.c */
#define V9X_DIAG_VSA100_ROM  V9X_DIAG_PATH("VSA100.ROM")    /* vsa100_probe_win32.c */
#define V9X_DIAG_TDFX2D_TXT  V9X_DIAG_PATH("TDFX2D.TXT")    /* tdfx_2d_win32.c */
#define V9X_DIAG_TDFX3D_TXT  V9X_DIAG_PATH("TDFX3D.TXT")    /* tdfx_3d_win32.c */
#define V9X_DIAG_GL3P_INI    V9X_DIAG_PATH("V9XGL3P.INI")   /* glide3_session_win32.c */
#define V9X_DIAG_SIS3D_TXT   V9X_DIAG_PATH("SIS3D.TXT")     /* sis6326_3d_win32.c */
#define V9X_DIAG_MGA2D_TXT   V9X_DIAG_PATH("MGA2D.TXT")     /* mga2d_win32.c */
#define V9X_DIAG_TIME_INI    V9X_DIAG_PATH("V9XTIME.INI")   /* vga_timing_win32.c */
#define V9X_DIAG_GDI_INI     V9X_DIAG_PATH("V9XGDI.INI")    /* gdi_smoke_win32.c */
#define V9X_DIAG_TEXT_INI    V9X_DIAG_PATH("V9XTEXT.INI")   /* gdi_smoke_win32.c /textdump */
#define V9X_DIAG_IOTR_INI    V9X_DIAG_PATH("V9XIOTR.INI")   /* io_trace_win32.c */
#define V9X_DIAG_ACCEL_INI   V9X_DIAG_PATH("V9XACCE.INI")   /* gdi_smoke_win32.c */
#define V9X_DIAG_SYNC_INI    V9X_DIAG_PATH("V9XSYNC.INI")   /* settings_syncmodes.c */
#define V9X_DIAG_TC32_INI    V9X_DIAG_PATH("V9XTC32.INI")   /* trio_ctx_probe.c (Win32 arm) */
#define V9X_DIAG_TC16_INI    V9X_DIAG_PATH("V9XTC16.INI")   /* trio_ctx_probe.c (Win16 arm) */
#define V9X_DIAG_W16L_INI    V9X_DIAG_PATH("V9XW16L.INI")   /* win16lock_probe_win32.c */
#define V9X_DIAG_SCLP_INI    V9X_DIAG_PATH("V9XSCLP.INI")   /* surface_clip_probe_win32.c */
#define V9X_DIAG_R3DP_INI    V9X_DIAG_PATH("V9XR3DP.INI")   /* r3d_probe_win32.c */
#define V9X_DIAG_GLP_INI     V9X_DIAG_PATH("V9XGLP.INI")    /* gl_probe_win32.c */
#define V9X_DIAG_GLIDP_INI   V9X_DIAG_PATH("V9XGLIDP.INI")  /* glide_probe_win32.c */
/* V9XUPD.EXE: what the last check and update did, and the last report code
 * sent (settings_status.c reads it back for Copy report). 8.3, unlike the
 * V9XUPDATE.INI / V9XSUBMIT.INI the server brief suggested. */
#define V9X_DIAG_UPDATE_INI  V9X_DIAG_PATH("V9XUPD.INI")    /* update_win32.c */
#define V9X_DIAG_REPORT_INI  V9X_DIAG_PATH("V9XRPT.INI")    /* update_win32.c */

/* The OpenGL ICD (src\opengl). A log rather than an INI: the ICD's calls
 * are ordered and unbounded, and their order is the evidence. */
#define V9X_DIAG_GL_LOG      V9X_DIAG_PATH("V9XGL.LOG")     /* gl_icd.c */

/* GLIDE2X.DLL (src\glide), the same reasoning: ordered, unbounded calls. */
#define V9X_DIAG_GLIDE_LOG   V9X_DIAG_PATH("V9XGLIDE.LOG")  /* glide_dll.c */
/* GLIDE3X.DLL (src\glide3), for the same reason. */
#define V9X_DIAG_GLIDE3_LOG  V9X_DIAG_PATH("V9XGLD3.LOG")   /* glide3_census.c */
/* ATI3DCIF.DLL (src\cif), for the same reason. */
#define V9X_DIAG_CIF_LOG     V9X_DIAG_PATH("V9XCIF.LOG")    /* cif_dll.c */

/* DOS tools. Defaults only: each accepts /out: to redirect, which stays the
 * recovery route when C: is absent or read-only (vga_survey_dos.c prints it
 * as the advice when the default path fails). */
#define V9X_DIAG_SURV_INI    V9X_DIAG_PATH("V9XSURV.INI")   /* vga_survey_dos.c */
#define V9X_DIAG_VBE_TXT     V9X_DIAG_PATH("V9XVBE.TXT")    /* vbe_inventory_dos.c */
#define V9X_DIAG_APER_INI    V9X_DIAG_PATH("V9XAPER.INI")   /* vlb_aperture_dos.c */

#endif /* VELOCITY9X_DIAGPATHS_H */
