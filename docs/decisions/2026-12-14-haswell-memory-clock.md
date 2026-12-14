# Haswell clocks and panel controls, first runs (2026-12-14)

**Build.** Branch `hsw-panel-clocks`, commit `e6964a9d`: sdz's GitHub PRs 51
and 52, reworked (docs\plans\panel-controls.md). The packages were built
from that tree just before the commit, so the probes name the build
`8bce7d7c-dirty`; the content is the same.

**Machines.**

- The i5-4570, a desktop HD 4600 (8086:0412), on the LAN.
- sdz's Dell Precision M4800, a mobile HD 4600 (8086:0416), over remote
  help (M-R177KX). sdz offered it in chat on 2026-12-13 and was told before
  it restarted.

Both were installed by the release runner.

Evidence: [panel-controls-2026-12-14/](../probe/panel-controls-2026-12-14/).

## Clocks (PR 52)

V9XHW.INI after the install:

| Key | i5-4570 (0412) | M4800 (0416) |
|---|---|---|
| ClockDetector | haswell-rps-ddr3 | haswell-rps-ddr3 |
| ClockStatus | valid | valid |
| CoreClockKHz | 1150000 | 1300000 |
| MemoryClockKHz | 800000 | 800000 |
| RenderClock | rp0-granted | rp0-granted |

- **Core clock.** The i5-4570's 1150 MHz is the RP0 grant
  (`Rpstat1=00040B88`), the same value as the measurement in
  [2026-11-19-sandybridge-render-clock-rp0.md](2026-11-19-sandybridge-render-clock-rp0.md)
  and earlier. The M4800's i7-4800MQ GT2 reports 1300 MHz, its own RP0.
- **Memory clock.** Both machines report 800 MHz, which is DDR3-1600. I did
  not check this against either machine's DIMMs. The raw MC_BIOS_REQ and
  MC_BIOS_DATA values were not published, so the ratio and reference behind
  the 800 are not on record. The host tests cover the decode
  (tests\host\test_intel_hsw.c).
- **What changed from the PR.** PR 52 reported clocks for 0416 only. The
  0412 result above shows the same registers answer on the desktop part,
  so all three Haswell rows (0412, 041E, 0416) now report clocks. The 041E
  row has not run.

## Panel controls (PR 51)

- **i5-4570.** `PanelControls=00000000`: the desktop part has no internal
  panel, so the hook answers 0 and the settings page shows no Panel tab.
- **M4800.** `PanelControls=0000521F`: the signature (52h) and all five
  groups (LCD, fitter, CSC, gamma, backlight). The Velocity9x Panel tab
  appears. It reads back the profile sdz had saved while testing PR 51,
  `1,4,3,7,11,2,11,11,11`: Medium filter, Force 4:3, backlight 20 %,
  contrast and saturation 100 %, gamma 0.9, full gains
  ([screenshot](../probe/panel-controls-2026-12-14/m4800/panel-tab.png)).
  So the reworked profile parser reads the PR's string unchanged, and the
  backend's readback agrees with it. Nothing was applied from the tab. The
  dialog was closed with Cancel.

## Probes

- **i5-4570.** 9 of 9 runs exit 0, every check PASS.
- **M4800.** 5 of 6 runs exit 0. V9XGLIDP failed with `FlipFront` and
  `FrontKept`: the front buffer read 0000 where F800 was expected, after a
  flip. This was on boot 249, the first boot after the install, and a
  second run there failed the same way. On the same boot:
  - with the profile commented out of SYSTEM.INI, it passed;
  - with each control group alone (fitter `1,4`, backlight `3`, CSC
    contrast `7`, gamma `2`), each passed;
  - with the full profile back, it passed twice.

  After a reset (boot 250), with the full profile applied from boot, it
  passed again. So the failure was seen only before the first SYSTEM.INI
  change on the install boot, and could not be reproduced afterwards. It is
  not explained. A panel apply around a mode set on the install boot is
  one candidate, but nothing above shows it. There is no earlier V9XGLIDP
  run on this machine to compare against. FlipFront has failed the same
  way before on other machines (0.32.0 on A8U4I5, 0.47.0 on M-JJN1ZZ).

  sdz's SYSTEM.INI was put back byte for byte after each change. I checked
  this by fetching the file and comparing it.

## Not tested

- Applying a profile from the tab, and restoring firmware settings from it.
- Whether a setting survives a full-screen DOS box.
- Whether each control has the effect on screen that its name says.

sdz reports that PR 51 did all of these on this machine before the rework,
but no record came with it. The rework keeps the register sequences, and
the host tests (sdz's cases, kept) show the same register writes.
