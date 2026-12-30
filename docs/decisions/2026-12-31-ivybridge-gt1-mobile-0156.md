# Ivy Bridge GT1 mobile (8086:0156) claimed from a DOS survey: the laptop HD 4000's layout with the HD 2500's thread limits

Date: 2026-12-31
Status: **claimed from one DOS survey; not run.** Report V9X-9AZES8, which gives
no contact. Branch `ivb-gt1-mobile`.

## The survey

[`toshiba-c870-ivb-gt1-0156-vgasurv-2026-12-29-b448cd08f.ini`](../probe/references/toshiba-c870-ivb-gt1-0156-vgasurv-2026-12-29-b448cd08f.ini),
V9XSURV `/rom` build `b448cd08f`, DOS 8.00, query-only, `Complete=yes`. The copy
here leaves out the 60,928-byte BIOS image, which is on the report. The machine by
its owner's account: a Toshiba Satellite C870-E2K with its processor changed to a
Pentium 2020M, 6 GB of RAM, a 1600x900 panel; Windows 98 SE starts on the standard
VGA driver. Beside the laptop HD 4000 this path runs on
([audit](2026-11-05-w9qi75e0-ivb-mobile-audit.md)):

| | 0156 (survey) | 0166 (W9QI75E0) |
|---|---|---|
| CPU signature | `306A9` | Ivy Bridge |
| BAR0 (GTTMMADR) | `C0000004`, 64-bit, high dword 0 | `E1400004`, the same |
| BAR2 (GMADR) | `B000000C`, 64-bit prefetchable, high dword 0 | `D000000C`, the same |
| BAR4 | I/O `3000` | I/O `6000` |
| GGC (50h) | `0211`: 64 MiB stolen, 2 MiB GTT | `0211` |
| BDSM (5Ch) | `ABA00001` | `9BA00001` |

It is the only display device, so there is no second GPU to leave alone.

- **Modes.** The BIOS lists 39 numbers and describes 12: 640x480, 800x600,
  1024x768 and 1600x900 at 8, 16 and 32 bpp, every one with its frame buffer at
  `B0000000`, which is BAR2. The panel's own size is there, so this laptop does not
  have the fault of [GitHub issue 96](../issues/2026-12-30-github-96-hd3000-laptop-panel-size.md).
- **The panel.** The EDID prefers 1600x900 at 100.00 MHz. That is under the
  165 MHz above which `v9x_vbios_edid_plan` acts, so nothing of its BIOS is
  written.
- **800x600 at 8 bpp has a pitch of 832**, not 800, as in the HD 2500's and an
  HD 4000's surveys. The driver takes the pitch from the BIOS's mode record.

## What changed

- `8086:0156` is an alias of `hd4000-ivb` with its own 16-bit device row, as the
  other Ivy Bridge parts are.
- `V9X_INTEL_IS_IVB_GT1` (`intel_gma.h`) names the GT1 ids, `0152` and `0156`. The
  HAL asks it in both places that depended on `0152` alone: the thread limits
  (48 pixel, 36 vertex; [why](2026-11-20-ivybridge-gt1-hd2500.md)) and GT1's
  workaround list. The report asked for the first; without the second the chip
  would have got GT2's workarounds.
- The gamma ramp's list of chips has it. The laptop HD 4000 is on that list
  without a run, and so is this.

i915 and Mesa (as read for the
[id audit](../reference/2026-11-13-pci-device-id-audit.md)) list `0156` as the
mobile Ivy Bridge GT1, with `0152`'s limits.

## Checks

- Host tests: which ids are GT1, and the gamma list. The first did not build
  before the macro existed.
- `run-checks.ps1` passes; the built INF names `PCI\VEN_8086&DEV_0156`.
- The 16-bit driver's `_TEXT` is 57,239 bytes of its 57,344, 146 more than
  `95867c9df`'s. 105 are left, less than this row took: the next id needs
  something moved out first.

## Not established

- **Anything on this chip.** No package has been sent to the owner.
- **The 64 MiB mapping.** This path does not retry a refused one. It would show as
  `Stage=fail-hardware-dpmi-map` in `V9XBOOT.INI`.
- **Flips**, if the panel is not on pipe A: the HAL declines them then.
- **The render clock's top**, read from the chip as on the others.
- Windows 98 with 6 GB of RAM is the owner's to have solved; they say it starts.

`015A`, the server GT1, stays unclaimed: no survey.
