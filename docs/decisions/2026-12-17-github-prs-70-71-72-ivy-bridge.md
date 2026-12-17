# GitHub PRs 70, 71 and 72 (sdz): Ivy Bridge at DDI 7, GDI on the blitter, clocks

Date: 2026-12-17. Build `3bc1af42`: the three merged onto main `d08e3d0c`,
unchanged. The full gate passed on it.
Evidence: [github-prs-70-72-2026-12-17](../probe/github-prs-70-72-2026-12-17/).

| Machine | Chip | Result |
|---|---|---|
| M-5TE0RH (sdz, Glass98, 1720x1440x16) | HD 4000 `8086:0162` | all pass but V9XGLIDP, which fails without the PRs too |
| M-KCC008 (1280x1024) | HD 2500 `8086:0152` | all pass |
| Dev i5-4570 | HD 4600 `8086:0412` | all pass, clocks unchanged |

## PR 70: DDI 7 without T&L

On M-5TE0RH, main did not finish V9XD32: it stopped in T19 at the program
`Push`, at the 120 second limit, at default and at `/ddi6`. The `/ddi6` run also
read plain white from the T21 and T22 textures, the fault the PR describes. That
run followed the stuck one, so what it inherited is not separated from what
Explorer left. With the PRs both runs pass, pixel shader 1.1 included.

The first run with the PRs skipped every shader test. The cause was the probe:
the stuck baseline had left `V9XD32.EXE=6` in SYSTEM.INI. The line was removed
and the run repeated (boot 32). V9XD32 should clear its own key at the start.

**The other engines that raise a DDI 6 object to DDI 8 had the same fault.** It
was reproduced on the GMA 950 and VMware and fixed for all of them the same day
([issue](../issues/2026-12-17-ddi8-over-a-ddi6-object-untextured.md)).

Sandy Bridge is included in the PR and has been run on nothing.

## PR 71: GDI copies, inversion and icons

The PR's text names the HD 4000; its code turns the path on for all three Ivy
Bridge rows. The HD 2500 is now measured: `V9XGDI /accel` PASS at 16 bpp, 20 of
20 comparisons, no timeout before the injected one. Medians of three V9XGDIT
runs, in microseconds:

| Operation | 16 bpp | 32 bpp |
|---|---:|---:|
| Screen copy 256x256 | 32 | 67 |
| Destination invert 256x256 | 36 | 69 |
| Solid-brush XOR 256x256 | 36 | 69 |
| Halftone drag outline | 47 | 63 |
| Stock icon 32x32 | 17 | 150 |

These agree with sdz's HD 4000 figures. The HD 2500 was not timed without the
path. Not run: `/accel` at 32 bpp on the HD 2500, and anything on the mobile
HD 4000 (`0166`).

## PR 72: clocks

HD 4000: 1150 MHz and 1000 MHz (DDR3-2000). HD 2500: 1050 MHz and 666.667 MHz
(DDR3-1333). HD 4600, whose decode was refactored: 1150 and 800, as before.

## Found on the way

V9XGLIDP on M-5TE0RH reads 0 from the front buffer after a flip (`FlipFront`,
`FrontKept`), with and without the PRs. The HD 2500 passes. Not looked into.
