# The mobile HD 4600 (8086:0416) binds as an alias of the desktop HD 4600, from one user's report

Date: 2026-12-13
Machine: none here. No 0416 has run this driver on any machine we reach.

## The report

A user on VOGONS (thread "Velocity9x", post of 2026-12-12) ran the 1.6.0
intel-gma package on a Dell Precision M4800 (Haswell, mobile HD 4600)
running coreboot and SeaBIOS, with the iGPU enabled and no other display
card. They added only the device id to the INF. Their account:

- it works; OpenGL works (Quake 2);
- a 3DMark run finished (their screenshot shows 4,499 3D marks);
- "some issues with D3D", not described;
- some DOS games "twitchy" in full screen.

No V9XHW.INI, report code or survey came with it, so it does not show
which path the driver took. Before this change the 16-bit driver matched
only the ids in its strict list, so an INF-only edit may have run a
fallback rather than the Haswell path; the report cannot tell.

## Decision

`8086:0416` is an alias of `hd4600-hsw` in the intel-gma manifest, as
`8086:041E` is ([2026-10-23](2026-10-23-haswell-hd4400-041e-alias.md)):
its own INF model line, marked "not validated", and its own
`V9X_HW16_DEVICE` (`v9x_hsw_hd4600_mobile_device`), everything else the
0412's: the Haswell open and forcewake, engine type GEN75, the Direct3D
word, the heap layout, write-combining through PAT. It joins the HAL's
identity check (`intel_backend.c`) and the 16-bit Gen7 test
(`intel_hw16.c`). The PCI id audit
([2026-11-13](../reference/2026-11-13-pci-device-id-audit.md)) already
named 0416 as the first Haswell GT2 id to add.

Not given to it: the Haswell texture pool, which the mini-VDD and
`intel_pool16.c` gate to the i5-4570's subsystem (1028:05A4), as for
041E.

Why an alias and not more: the GT is the same GT2 silicon; the open
question is the display, which in a laptop is an eDP panel. The driver
sets modes through VBE and flips plane A; plane-A flips have been measured
on the desktop HD 4600 and on Ivy Bridge laptops (0166), not on a mobile
Haswell. A misbehaving panel path would show as flips or modes going
wrong, which the user's next report should say.

## What is owed

- A report from the M4800 on this build: V9XHW.INI (or a V9XTRACE report
  code) to confirm the Haswell path, and what the Direct3D issues are.
- The names of the DOS games that twitch in full screen, against the
  known full-screen DOS return issue on Gen7.

Gates: `run-checks.ps1` (the backend registry regenerated); the built INF
names `PCI\VEN_8086&DEV_0416`.
