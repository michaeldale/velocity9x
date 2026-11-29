# G41 GMA X4500 (`8086:2E32`) claimed as the G45's alias, from one survey

Date: 2026-11-28. Source: GitHub issue 34, a `V9XSURV` report (survey
build `b3996f07`, 0.60.0) from an Acer board with a Pentium E5800. The
reporter runs the `intel-gma` package on an HD 4600 and found it does not
bind here: `8086:2E32` was not in the package.

## What the survey shows

- Function 0 is `8086:2E32` revision 03, class 030000, the only display
  device.
- BAR0 `FE400004`: 64-bit memory, as the G45's register BAR. BAR2
  `D000000C`: 64-bit prefetchable, where VBE's linear frame buffer is.
  BAR4 I/O at `EC00`. The G45 and Q45 surveys
  ([record](2026-10-23-g4x-gma4500-from-surveys.md)) have the same form.
- GGC (config 52h) reads `0350`.
- VBE 3.0, "Intel(r)Eaglelake Graphics Chip Accelerated VGA BIOS",
  32 MiB (511 x 64 KiB).

Linux `intel-gtt.c` treats the G41 as `IS_G4X` with the G45 and Q45, so
the GTT is at BAR0 + 2 MiB and the 3D engine is the G45's.

## What changed

`8086:2E32` is the G45's alias, as `0046` is the `0042`'s: its own
`V9X_HW16_DEVICE` (`v9x_g41_x4500_device`) with the G45's fill engine and
write-combining, the backend's id list, both comparisons in
`V9xPciReadIntelGttConfig`, the backend registry and the INF (an alias in
`family.psd1`). Same design, same fix.

## First run, 1.1.0 (owner's report, 2026-11-28)

On issue 34 the owner ran the released 1.1.0 (`381bbe57`) `intel-gma`
package and attached `V9XBOOT.INI` and `V9XHW.INI`
([../probe/github-34-g41-1.1.0-2026-11-28/](../probe/github-34-g41-1.1.0-2026-11-28/)). Their words: "Seems to work fine";
3DMark 99 Max scored 4712; its first test "appeared to be capped at
60FPS despite having VSYNC disabled".

- `V9XBOOT.INI`: `Stage=enable-ok`, aperture from BAR2 (`d0000000`),
  16 MiB mapped (`DpmiMap=01000000:ok`), the BIOS's MTRRs plus ours
  (`MtrrWrite=ok`). The file was written at a 640x480x8 desktop.
- `V9XHW.INI`: `Adapter=Intel GMA X4500 (G41)`,
  `Direct3D=hardware-gen4`, `GdiAcceleration=gdi-copy-overlap`,
  `EngineCaps=00440614`, `Direct3DMode=none`, no `EngineStamp=` line,
  `EngineStatusEnable=map-refused`, `HwCursor=base-refused`.

What these say, read against the code:

- **`Direct3DMode=none` is the Enable-time value**, not evidence that
  Direct3D was off for 3DMark. On this family `V9XHW.INI` is rewritten
  at every Enable before the engine is mapped, and only the stamp at
  DirectDraw start rewrites `Direct3DMode=` and adds `EngineStamp=`
  (`dd16.c`, `v9x_dd_publish_engine_stamp`). No `EngineStamp=` means no
  DirectDraw start since the last mode set, so the file cannot answer
  the question. `map-refused` is the normal first-Enable reading here,
  as on the GL40 ([record](2026-11-05-gm45-gl40-field-report.md)).
- **`HwCursor=base-refused` is by design**: the hardware cursor (PR 32)
  takes a base only for the Gen3 parts `i9xx_cursor.c` lists; any other
  device id returns UNSUPPORTED, which `cursor16.c` names
  `base-refused`. The software cursor is used.
- **The 60 fps cap** fits the flip policy, not the setting: Gen3 to
  Gen5's plane base latches at the vertical blank however it is
  written, so an unsynced flip is held until the blank
  (`v9x_scanout_unsynced_base_latches`,
  [record](2026-11-07-gen3-unsynced-flip-held.md)). On this design an
  application's "vsync off" cannot present faster than the refresh.
  Haswell has async flips ([record](2026-11-19-haswell-vsync-off-async-flips.md));
  Gen4 has none here. Not measured on the G41.

Still owed: a `V9XHW.INI` taken while a Direct3D program runs, or a
V9XTRACE report straight after one, at a 16 bpp desktop.

## Not known

Before 1.1.0 nothing had run on a G41. The GM45 and the G45-class field report
(issue 3) are the nearest evidence. The BIOS lists 640x480 to 1920x1440
at 8, 16 and 32 bpp, 1280x1024 included, which is the attached monitor's
(a Dell 19-inch panel by EDID).
