# Built-in panel controls

Image size, scaling filter, backlight, contrast, saturation, gamma and
white balance for a laptop's internal panel, from a "Velocity9x Panel" tab
in Display Properties.

## Where it came from

sdz wrote the feature for the mobile HD 4600 (8086:0416) in a Dell
Precision M4800, and sent it as GitHub PR 51. The same author sent PR 52,
the Haswell clock report. Both were reviewed on 2026-12-14 and reworked
before merging, for two reasons:

- They broke the C rules. PR 51 had an `enum` in a header shared by the
  16-bit and 32-bit images, a function defined in a header, `goto`, missing
  braces, short unprefixed names and bare register numbers. Both PRs had
  `<windows.h>` in a chipset file, which check-tree refuses.
- PR 51 was written for one chip. The display files called Haswell
  functions directly, the settings page checked for 8086:0416, and the
  backlight was keyed to one Dell subsystem id inside the register code.

sdz's two commits are kept as they were. The rework is a separate commit
on top of them.

## Design

Three layers, so that another chip adds a backend without touching the
other two:

| Layer | Files | Knows about |
|---|---|---|
| Protocol and profile | `include\velocity9x\panel_controls.h`, `src\common\panel_profile.c` | Fields, option indices, capability bits, the DCI operations, the SYSTEM.INI string. OS-free and chip-free. Shared by the settings page, the 16-bit driver and the host tests. |
| Display glue | `src\display16\panel16.c` (+ `.h`), calls in `dd16.c`, `ddi.c`, `enable16.c` | When to act. It answers `V9X_DDPANEL`, releases the panel before every BIOS mode set and Disable, and reapplies the saved profile after every other event. It touches no register. It is compiled only where the family defines `V9X_HW16_PANEL_CONTROLS`. |
| Chip backend | the family's `panel_controls` hook (`hw16.h`); for Haswell `src\display16\intel_hsw_mmio16.c` (register window and hook) and `src\chipsets\intel\hsw\hsw_panel.c` (register sequences, OS-free, host-tested) | Registers. It picks its own chips, reports the `V9X_PANEL_CAP_*` groups it can drive, and maps the option indices onto them. |

The settings page (`tools\diag\settings_panel.c`) shows the tab whenever
the driver's QUERY answer includes `V9X_PANEL_CAP_LCD`. It offers only the
groups the answer names.

### Adding a chip

1. Write a backend with three behaviours:
   - QUERY reads only and returns the capability bits;
   - APPLY first puts back the previous apply, then applies the profile,
     and remembers each register's old value;
   - RELEASE puts back every register that still holds what APPLY wrote.

   A field left at 0 means "keep the firmware's value". A register someone
   else has changed since the apply belongs to them, so RELEASE leaves it
   alone.
2. Map the option indices in `panel_controls.h` onto the chip, and
   document any option it cannot honour. A backend may support some
   groups and not others.
3. Point the family's `panel_controls` hook at the backend, and define
   `V9X_HW16_PANEL_CONTROLS` in the family manifest.
4. Write a host test against a register array, as
   `tests\host\test_panel_controls.c` does for Haswell.

Neither the protocol, the profile nor the page changes. A new option (a
new index, or a new field) does change all three, together.

## Haswell backend, what is known

- **Route.** The eDP transcoder's input select chooses the pipe. If the
  pipe also feeds another transcoder (a cloned output), the backend
  refuses.
- **Image size and filter.** These use the one panel fitter bound to that
  pipe. The contributed code also requires bits 22:21 of 7F008h to read 0
  before it moves the fitter. Neither the PR nor i915 names that register.
  It is kept as written and marked unidentified in `hsw_panel.c`.
- **Colour.** Contrast, saturation and the gains go through the pipe CSC.
  An existing matrix is decoded back into those controls, so changing one
  keeps the others. A matrix nothing here could have built is left to
  whoever set it. Gamma uses the 8-bit legacy palette, with five presets.
- **Backlight.** It uses BLC_PWM_PCH_CTL2, and only on machines listed in
  `v9x_hsw_panel_pwm_machines`. Each row is a measurement: the Dell
  Precision M4800 (subsystem 05CC:1028), from sdz. Another machine may
  drive its backlight elsewhere.
- **Engine closed.** The register window is bound only while the 2D engine
  is open. The Disable event releases the panel before the engine closes.
  A BIOS mode set while the engine is already closed finds nothing to
  release. The next event reapplies on top of whatever the BIOS left, after
  RELEASE has compared and restored what it can.
- **Diagnostics.** V9XHW.INI's `PanelControls` is the QUERY answer: 0 with
  no panel or no engine, `52xx` with the capability bits.

## GM45 backend, what is known

From sdz's GitHub PR 76, for the GMA 4500MHD (8086:2A42) in a Dell
Latitude E4300 (1280x800 LVDS), reworked here on 2026-12-22 as PR 51 was:
the C rules (names, named register fields with their i915_reg.h names,
comments), the backlight's machine in a table, shorter wait bounds. The
behaviour is the contribution's, held by its host test unchanged. Not run
on hardware here.

- **Route.** LVDS's pipe select chooses the pipe. Any other output
  enabled (VGA, SDVO, DisplayPort) and the backend reports nothing.
- **Image size and filter.** The panel fitter in its automatic modes:
  fill, preserve aspect (pillar- or letterbox), and the filter. Three new
  capability bits say what the page may offer: `AUTO_ONLY` (no
  programmed ratios), `CENTER` and `RGB`.
- **Centred 1:1.** Made without the fitter: the active size reduced and
  the blank and sync moved by half the difference, so LVDS's border fills
  the rest. It powers the panel off, stops the pipe, writes the timings
  and brings it all back, so the screen goes dark for a moment; it is
  offered only in the one arrangement measured (border on, panel settled,
  the other pipe off) and undone at once if the pipe does not read back
  as programmed.
- **Colour.** No CSC on this pipe, so contrast, gamma and the red, green
  and blue gains are folded into the 8-bit palette (`RGB`), and
  saturation is hidden. Only for a 5:6:5 or X8:8:8:8 desktop whose
  palette is bypassed or the backend's own. Turning the plane's gamma on
  or off blanks the plane for one frame.
- **Backlight.** BLC_PWM_CTL in combination mode, only on machines in
  `v9x_gm45_panel_pwm_machines`: the E4300 (subsystem 024D:1028).
- **Shared with Haswell.** The saved firmware palette and the gamma
  curves became external symbols in the PR (`v9x_intel_saved_palette`,
  `v9x_hsw_panel_gamma_entry`), one copy for both backends. A design
  change under the C rules; Michael agreed to it on 2026-12-22.

## Status

- Host tests: profile parse and format, and the Haswell backend against
  the M4800's register layout (sdz's cases, kept).
- Hardware, 2026-12-14
  ([2026-12-14-haswell-memory-clock.md](../decisions/2026-12-14-haswell-memory-clock.md)):
  - on sdz's M4800 the reworked driver reports `PanelControls=521F` (all
    five groups); the tab appears and reads back sdz's saved profile;
  - on the i5-4570 it reports 0 and shows no tab.
- Still owed on the M4800: applying from the tab, restoring the firmware's
  settings, a full-screen DOS box, and each control's effect on screen.
  For that, a test build was posted on PR 51 on 2026-12-14:
  `velocity9x-1.8.0-b3f7b8be-intel-gma-hsw-panel-test.zip` (the intel-gma
  package at `b3f7b8be` with a TESTBUILD.TXT, SHA-256
  `D3B5FEF92D1FBA4B54B4034287B1F0629EB3D5882D85B867133B5BAC6D46B4C7`). The
  reply also asks sdz what 7F008h is.
  One Glide flip failure there on the install boot could not be reproduced;
  it is recorded in the same decision.

## Later

- Other mobile Haswell ids (HD 4400 0A16, HD 5000/5100), once one is in
  the INF.
- Ivy Bridge and Sandy Bridge mobile have different fitter and CSC
  registers, so each needs a backend of its own.
- ATI panels: the RS880 and X1300 mobile rows already have panel timing
  code (`panel_rows`, `panel_scanout`); scaling and backlight would be new
  backends.
