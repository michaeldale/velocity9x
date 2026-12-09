# The Mobility HD 4200's panel at its own 1366x768: carrier mode, scaler off

Date: 2026-12-09. Machine: M-08VNTK (Daniel, GitHub 37), Toshiba
C660D, Mobility HD 4200 `1002:9712`, Windows 98 SE, agent 0.20.1, remote
help. Builds: `cf2193c6-dirty` (the change below). Evidence:
[`../probe/rs880-hd4200-2026-12-09/panel/`](../probe/rs880-hd4200-2026-12-09/panel/).
Plan: [`../plans/display-native-modes.md`](../plans/display-native-modes.md),
step 0.

## What the BIOS does

V9XRVMM taught the D1 timing and scaler registers. Read at VBE 1024x768x32
(`V9XRVMM-panel-1024x768x32.INI`, read-only):

| Register | Value | Reading |
|---|---|---|
| D1CRTC_H_TOTAL / H_BLANK_START_END | `5F5` / `007005C6` | 1526 total, 1478 - 112 = 1366 active |
| D1CRTC_V_TOTAL / V_BLANK_START_END | `315` / `00140314` | 790 total, 788 - 20 = 768 active |
| D1MODE_VIEWPORT_SIZE | `04000300` | 1024x768 |
| D1SCL_SCALER_ENABLE / TAP_CONTROL | `1` / `101` | scaler on |
| D1GRPH_PITCH / X_END | `400` / `400` | 1024 |

The panel is driven at its own 1366x768 whatever VBE mode is set, and
the scaler stretches the 1024x768 viewport across it. The VBE lists no
wide mode (survey, boot 5). The panel's EDID, read after this change's
install, prefers 1366x768 (`install-V9XMODES.INI`
`Edid=v=0103 preferred=1366x768`). The survey had recorded the panel's
mode as not read.

## What was built

- `v9x_atom_panel_size` (`atom_ddc.c`) reads the panel's size from the
  AtomBIOS LCD_Info table, the timing Linux treats as the panel's native
  mode. Host-tested.
- `v9x_vbe_panel_rows` (`vbe_modes.c`) appends 1366x768 at 8, 16 and 32
  bpp over the widest published row at the panel's height (1024x768: VBE
  `0105`, `0117`, `0123`). The pitch is rounded to 256 bytes (Linux
  `radeon_align_pitch` on AVIVO), giving 1536, 2816 and 5632. Host-tested.
  It is compiled only where the hook exists: in `_TEXT` it took the 3dfx
  image 403 bytes past budget.
- The ati family's `panel_rows` hook (`hw16.h`, `V9X_HW16_PANEL_ROWS`)
  runs the PCI scan at load, then the two functions above for `9712`
  only. The code is in `rs880_panel16.c`, in LEAFCODE.
- The HD 4200 row's `enable_aperture` thunk calls
  `v9x_rs880_panel_scanout`. For a panel row, it first checks that D1's
  live active size is the panel's, refusing at stage 8 if not. It then
  writes D1GRPH pitch, X_END and Y_END and the viewport under
  D1GRPH_UPDATE's lock, and clears D1SCL_SCALER_ENABLE. These are Linux's
  `avivo_crtc_do_set_base` writes, plus the scaler disable
  `atombios_scaler_setup` asks for. No clock, PLL or CRTC timing is
  written. Any other row is left as 4F02h set it
  (`PanelScanout=vbe-mode`).
- `enable16.c`'s VBE aperture check compares a panel row against the
  carrier's width (below, boot 11).

Gates: host tests and `run-checks.ps1` passed on the final tree.

## What was measured

- **Install, boot 10** (`install/`): 6 of 6 probe runs exit 0 at
  1024x768x32. `V9XMODES.INI` publishes Row18-1a at 1366x768x8/16/32 with
  `src=dynamic`; `Recommendation=1366x768 reason=edid-preferred`.
- **Boot 11, first try** (`boot-1366/`), `Resolution=1366,768` by
  `.REG`: `Stage=fail-hardware-aperture`, `VbeDetail=stride-disagrees`.
  The VBE path's aperture check compared 4F01h's 1024-wide description
  of mode `0123` with the 1366-wide row. Fixed by comparing the carrier's
  width, under `V9X_HW16_PANEL_ROWS` only.
- **Boot 12** (`install2/`, the fix installed 8 of 8): 640x480 at 4 bpp
  on `vga.drv`. Boot 11's failure had made Windows store
  `BitsPerPixel=4`, `Resolution=640,480`, so the fixed driver was never
  asked for 1366x768. The probe run was stopped (its probes were timing
  out on the VGA desktop), and the agent rewrote the settings
  (`reg -Set`) to 32 bpp at 1366,768. This trap is in the plan.
- **Boot 13** (`boot13/`): `Stage=enable-ok`,
  `Surface=pitch=5632 bpp=32 w=1366 h=768`, `PanelScanout=panel`. The
  agent reports 1366x768, and the screenshot `desk1366.png` shows a
  whole desktop at that size. V9XRVMM:

  | Register | Boot 13 | |
  |---|---|---|
  | H/V_BLANK_START_END | `007005C6` / `00140314` | timing unchanged |
  | D1GRPH_PITCH / X_END / Y_END | `580` / `556` / `300` | 1408-pixel pitch, 1366x768 surface |
  | D1MODE_VIEWPORT_SIZE | `05560300` | 1366x768 |
  | D1SCL_SCALER_ENABLE | `0` | scaler off |

- **Probes at 1366x768x32** (`probes-1366/`, run with `-Baseline`, nothing
  installed): V9XD32 bpp16, V9XGLP, V9XGLIDP, V9XR3DP and V9XWPRS pass.
  V9XFBCMP's screen compare passes (`Differ=0`), but its wide-surface
  check fails: `WideResult=FAIL-FILL` on a 2080-wide surface, which is
  1.5 times the screen, while the HAL claims `DDCAPS2_WIDESURFACES`. At
  1024x768 the same check uses 1536 and passes. Filed as an
  [issue](../issues/2026-12-09-r6-fill-fails-2080-wide-surface.md); not
  caused by the panel change.
- **Boot 14** (`boot14-1024/`), `Resolution=1024,768`: `enable-ok`,
  `PanelScanout=vbe-mode`, scaler `1`, viewport `04000300`. The VBE's
  4F02h restores its own scaled setup, as the scanout hook assumes.
- **Boot 15**, back to 1366,768 by `reset`: the laptop did not check in
  again within 10 minutes. Boot 13 came up from the same settings by the
  same verb, so this is not attributed to the mode. Not known whether it
  hung, was switched off, or lost its network. Daniel was asked, in chat,
  to power-cycle.

## Not checked

- The panel by eye. Daniel was asked in chat; no answer yet.
- 8 and 16 bpp at 1366x768. Only 32 bpp was set; the 16 bpp V9XD32 run
  is the probe's own surface depth, not the desktop.
- A full-screen DOS box and back at 1366x768. The reset path reruns the
  same hook, but that is untested.
- DirectDraw and 3D games at 1366x768; 3DMark at that size.
- Why boot 15 did not come back.
