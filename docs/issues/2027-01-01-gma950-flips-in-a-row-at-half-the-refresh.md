# GMA 950: flips one after another come at 30 a second on a 60 Hz panel

Date: 2027-01-01. Measured on the netbook (W9QI2BE2), 1.14.0, Windows 98 SE, by dispbench on
2026-12-29 and 2026-12-31.

Status: open. Cause not looked into. No fix tried.

## Measured

| Test | A flip every | Refresh is 60 Hz |
|---|---|---|
| DBDD `Dd.Flip`, flips and nothing else | 2.0 refreshes | 29.9 a second |
| DB3D `FlipInterval`, 60 flips with `DDFLIP_WAIT` | 2.0 refreshes | 30 a second |
| The same with `DDFLIP_NOVSYNC` | 2.0 refreshes | 30 a second |
| DB3D `FlipSafety`, a flip, then a lock of the back buffer | 1.98 refreshes | 30 a second |
| DB3D `Flip.Vsync`, one flip, then a lock, timed by itself | 1.0 refresh | 61 a second |
| `WaitForVerticalBlank` | 1.0 refresh | 59.8 a second |

DB3D's rows are the same on both days; DBDD ran on the second. The `Flip.Vsync` row times single flips, which may hide the wait: each batch there is
one flip. The HD 4600, t630 and RIVA 128 flip at 60 a second in the same tests.

3D WinBench 98 wrote "The refresh rate was 30 Hz" on this netbook
[in September](../decisions/2026-09-24-netbook-3dwb98-quality-pass1.txt).

## What it may cost

A game that flips every frame and could pass 30 frames a second would be held there. Not seen in a
game, and frame rates above 30 with vsync on were not looked for in the older records.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId w9qi2be2-gma950-v9x -Environment metal -EndpointHost <guest> -Tools DBDD,DB3D -Db3dDepths 16
```

Fixed means `VsyncHz=60` under `[Test.FlipInterval]`.

Evidence: dispbench `docs/results/w9qi2be2-gma950-v9x`, runs `20261229-215432` and
`20261231-145946`.
