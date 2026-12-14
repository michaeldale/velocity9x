# Haswell laptops: every DirectDraw flip is declined on the built-in eDP panel

Date: 2026-12-13. Status: fixed (`75f6a72c`); the cause measured on the
reporter's M4800 2026-12-14 (last section). The reporter's own 3DMark
re-run is not yet reported.

## The report

V9X-S8SPGD, "D3D weirdness", from a VOGONS user (sdz) on a Dell Precision
M4800: HD 4600 mobile `8086:0416`, subsystem `1028:05CC`, desktop
1920x1080x32 on the laptop's own panel, 3DMark 2001 SE at 1024x768. The
user's description and video: flicker in 3DMark. Installed: our 1.6.0
V9XHAL, V9XGL, V9XMINI and V9XTRACE (65a58633); the user's own build of
V9XDISP.DRV ("mobile-panel") and of V9XSETP.DLL. The `0416` id was added
by hand; 1.7.0 binds it as an alias of the desktop HD 4600
([record](../decisions/2026-12-13-haswell-mobile-0416-alias.md)).

From the report's V9XSNAP.INI, one 3DMark 2001 SE run:

| Counter | Value | Reading |
|---|---:|---|
| `FlipHandled` | 0 | no flip done by the driver |
| `FlipDeclined` | 3297 | every flip handed back to DirectDraw's own copy |
| `DrawsIntoPresented` | 311108 | Direct3D drew into the buffer on screen: visible flicker |
| `Dp2Triangles` | 116,958,703 | drawing itself ran on the engine |
| `EngineFifoTimeouts`, `EngineResets` | 0 | no engine trouble |

On the i5-4570's desktop HD 4600 the same runs flip (`FlipHandled` in the
thousands, 2026-12-13 V9XPROF runs).

## Why, as far as the code says

Every Haswell flip path asks `v9x_hsw_scanout_live()`
(`src/display32/engines/hsw_scanout.c`), which requires transcoder A's
`PIPEACONF` (70008h) to be enabled and running
(`v9x_intel_hsw_scanout_live`, `src/chipsets/intel/hsw_display.c`), and
`v9x_hsw_in_vblank()` reads the timing from `TRANS_VTOTAL_A` (6000Ch).
When it says no, `v9x_flip_body` (`ddhal_core.c`) declines.

## Hypothesis (recalled from i915, not measured)

Haswell added a separate eDP transcoder in the always-on power well: its
configuration `PIPECONF_EDP` at 7F008h, its timings from 6F000h
(`TRANS_VTOTAL_EDP` 6F00Ch), and `TRANS_DDI_FUNC_CTL_EDP` at 6F400h, whose
bit 31 enables it and bits 14:12 choose the pipe feeding it (0 pipe A
always on, 4 pipe A on/off, 5 pipe B, 6 pipe C). A laptop's built-in panel
is normally driven pipe A -> eDP transcoder -> DDI A, with transcoder A
off. Then `PIPEACONF` reads disabled and every flip is declined, as
reported. The pipe's own registers (`PIPEADSL`, plane A) stay at pipe A's
addresses. Ivy Bridge and Sandy Bridge have no eDP transcoder.

Not checked on any eDP Haswell: the register values, whether transcoder A
reads disabled there, whether the eDP transcoder's VTOTAL holds the
panel's timing, and whether DSPASURF's latch at the blank behaves as on
transcoder A.

## Next

A test build for the reporter that (1) writes the three registers it reads
(`TRANS_DDI_FUNC_CTL_EDP`, `PIPECONF_EDP`, `PIPEACONF`) and the transcoder
chosen to `C:\V9XDIAG\V9XHSWTC.INI`, and (2) takes the eDP transcoder's
configuration and timing when `TRANS_DDI_FUNC_CTL_EDP` is enabled and fed
by pipe A. Check on the i5-4570 first that the desktop still chooses
transcoder A and flips.

## 2026-12-14: measured on the M4800

Fixed in `75f6a72c` (flip through the eDP transcoder when it carries
pipe A). On the reporter's M4800 (M-R177KX), running the PR 51/52 rework
HAL (`8bce7d7c-dirty`, same content as `e6964a9d`), the HAL's own record
`C:\V9XDIAG\V9XHSWTC.INI` read:

| Key | Value |
|---|---|
| `Chosen` | `edp` |
| `DdiFuncCtlEdp` | `82214002` (enabled, pipe A input) |
| `PipeConfEdp` | `C0000010` |
| `PipeConfA` | `00000000` (transcoder A off) |
| `VTotalEdp` / `VTotalA` | `04750437` / `04750437` |

So the hypothesis holds on this machine: the panel runs through the eDP
transcoder with transcoder A off. The snapshot of that boot had
`FlipHandled` 2, `FlipDeclined` 0 (only the release probes ran), and the
release probes' V9XD32 rows passed (`docs/probe/panel-controls-2026-12-14/`).
3DMark 2001 SE on the panel, the run that showed the flicker, has not
been repeated.
