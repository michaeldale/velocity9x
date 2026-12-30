# The laptop HD 3000 (8086:0126) claimed as the desktop one's alias

Date: 2026-12-29

Status: **claimed, not surveyed.** Built for the reporter of GitHub issue 96, who
ran it on 2026-12-29: the chip is recognised and 3DMark 2001 SE completes at 3535,
but the panel's own size is missing
([record](../issues/2026-12-30-github-96-hd3000-laptop-panel-size.md)).

## The report

HP EliteBook 8460p, i5-2520M, 1.13.0 (`15281c5e8`), Windows 98 SE, report
V9X-5SBAHE. The card is `8086:0126` SUBSYS `161C103C` rev 09, the only one in the
machine. The owner chose the desktop HD 3000 (`0112`) by hand; the driver's PCI
scan found nothing it claims, `V9XBOOT.INI` says `Stage=fail-hardware-present`,
and Windows ran `vga.drv` at 640x480x4.

## Why an id is expected to be enough

- i915's `INTEL_SNB_M_GT2_IDS` lists 0126 (with 0116) as the mobile side of the
  desktop's GT2, 0112 and 0122.
- The mobile Ivy Bridge `0166` ran with the id claimed and no other code: LVDS on
  pipe A behind the panel fitter, flips, Direct3D
  ([record](2026-11-05-w9qi75e0-ivb-mobile-intel-gma.md)).
- An i5-2450M laptop's BIOS (Acer E1-571, GitHub issue 13) lists 1366x768 at 8, 16
  and 32 bpp, linear, with the frame buffer at B0000000. It ran the `vbe` package.
- The BIOS timing patch (`intel_panel16.c`) starts at Ivy Bridge, so nothing of the
  panel's BIOS is written.

## What could stop it

- **The DPMI mapping.** This path maps 64 MiB (`V9X_HSW_MAP_BYTES`), and only the
  tier-0 families retry a refused mapping with a smaller one. The Acer above had
  16 MiB refused. It would read `Stage=fail-hardware-dpmi-map` with
  `DpmiMap=04000000:<error>`.
- **A panel on pipe B.** The HAL flips only while pipe A is live, so flips would be
  declined, not misdirected.

`vbe` is the package to go back to in either case.

## Room

The 16-bit driver's `_TEXT` is 57285 bytes of its 57344 in a dirty build with this
row. `0116` with it came to 57371, so it is not claimed: something has to move out
of `_TEXT` first.
