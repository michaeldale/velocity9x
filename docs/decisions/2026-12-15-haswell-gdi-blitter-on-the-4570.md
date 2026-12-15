# Haswell GDI on the blitter (PR 54) and the DOS display origin (PR 55), reworked and run on the i5-4570

Date: 2026-12-15
Machine: Dell i5-4570, HD 4600 `8086:0412`, Windows 98 SE, 1024x768
Build: branch `hsw-gdi-dos`, 1baddb3f. The packages and probes say
`e93063c9-dirty`: they were built by the passing run-checks from the
uncommitted rework, which was then committed unchanged as 1baddb3f.
V9XGDIT and V9XGDI carry `Build=1baddb3f`.
Evidence: [docs/probe/hsw-gdi-pr54-2026-12-15](../probe/hsw-gdi-pr54-2026-12-15/)

## What was taken

sdz's two commits (GitHub PRs 54 and 55) are kept as sent. The rework on
top of them:

- **PR 55** returns the scanout to (0,0) with VBE 4F07h after the desktop
  mode set. It moves out of `enable16.c` into the intel-gma family's
  `after_mode_set` hook (`src/display16/intel_scanout16.c`). The PR ran it
  on 0416 only; the hook runs it on all three Haswell rows.
- **PR 54** puts GDI copies, inversions and icon draws on the HAL's BCS
  ring. Its `GdiAccelHaswell` switch (default off) and 0416-only test are
  gone. The path is on for every Haswell row under `GdiAccel`. Ivy Bridge
  and Sandy Bridge share the engine type but are excluded by their chip
  bits.
- A BCS ring that is off now declines the call to the DIB Engine, with
  acceleration left on. As sent, that case poisoned GDI acceleration until
  the next boot.
- The packers moved from header bodies to `hsw_blt_pack.c`, and the code
  was brought to the C rules.
- intel-gma's `_TEXT` went 689 bytes over its budget, so `edid.c` moved to
  LEAFCODE, as on ati and nvidia.

## Measured

The release runner installed the whole intel-gma set (9 of 9 files
hash-matched, boot 500 to 501). Every probe passed and no verdict changed
against 1.7.0: V9XD32 at default, DDI 7, 6 and 5, V9XGLP, V9XGLIDP,
V9XR3DP, V9XWPRS 0.09 / 0.08 ms, and V9XFBCMP. V9XSNA read NOT-RUN, as it
did in 1.7.0. V9XHW.INI showed `GdiAcceleration=gdi-copy-overlap-invert-icon`.

V9XGDIT `16 32` ran three times with the path on (boot 501) and three
times with `GdiAccel=0` (boot 502), the DIB Engine alone. The table gives
median microseconds per operation:

| Operation | Off, 16 bpp | On, 16 bpp | Off, 32 bpp | On, 32 bpp |
|---|---:|---:|---:|---:|
| Screen copy 256x256 | 1,388 | 34 | 2,120 | 69 |
| Destination invert 256x256 | 5,234 | 35 | 10,431 | 67 |
| Solid-brush XOR 256x256 | 5,226 | 36 | 10,431 | 67 |
| Halftone drag outline | 529 | 42 | 951 | 66 |
| Stock icon 32x32 | 180 | 19 | 354 | 194 |
| Solid fill 256x256 | 14 | 14 | 41 | 40 |
| Halftone fill 256x256 | 14 | 14 | 23 | 23 |
| Opaque text | 8 | 8 | 10 | 10 |
| Transparent text | 6 | 6 | 7 | 7 |
| DDB upload 256x256 | 32 | 32 | 40 | 40 |
| 32-bit DIB upload 256x256 | 189 | 188 | 43 | 43 |
| Screen readback 256x256 | 985 | 937 | 1,458 | 1,449 |
| 32 lines | 319 | 308 | 598 | 588 |

V9XGDI `/accel` compares the screen with a reference DIB. It passed at
16 bpp (boot 503) and at 32 bpp (boot 504): `Compared`,
`PatternXorPixels` and `MaskedIconPixels` all PASS, 141 copies, with no
idle timeouts before the deliberate fault injection.

## What this does not show

- **The icon at 32 bpp.** It improves only from 354 to 194 µs here; PR 54
  reports 382 to 36 on the M4800. The cause was not looked for. The
  sent build cannot be run on this 0412 for an A/B, because it accepts
  0416 only.
- **The DOS origin reset.** It ran at every boot and mode switch above
  with no visible effect and nothing broken. The case it fixes, a DOS game
  that pages its display, was run later the same day, once Michael
  allowed a DOS program here:
  [2026-12-15-haswell-dos-display-origin.md](2026-12-15-haswell-dos-display-origin.md).
- **The cold-ring decline** was not provoked. It is not known whether
  GDI ever reaches a stopped ring in practice.
- The 0416 and 041E rows were not run with this rework. The 4570 did not
  hang or restart.
