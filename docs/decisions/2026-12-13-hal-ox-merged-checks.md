# The -ox HAL (2832e696) passes the release probes on four machines and three families' engines

Date: 2026-12-13

`2832e696` compiles the HD 4600's draw path and seven shared HAL files
(`ddhal_core`, `d3d_fog`, `d3d_place`, `d3d_handles`, `d3d_tnl`,
`d3d_raster`, `d3d_select`) with Open Watcom's `-ox`, on the strength of
[2026-12-13-haswell-hal-ox.md](2026-12-13-haswell-hal-ox.md) and its
[V9XD32 record](2026-12-13-haswell-hal-ox-v9xd32.md). The shared files run
on every engine, so the whole family packages built from that commit went
through `run-release-checks` on every machine online that had no reason to
be left alone. Evidence:
[hal-ox-merged-checks-2026-12-13/](../probe/hal-ox-merged-checks-2026-12-13/),
the runner's own record in `runner-record.md`.

## Machines

| Machine | Package | Engine | Boot | Installed |
|---|---|---|---|---|
| i5-4570, HD 4600 | intel-gma | Haswell | 494 to 495 | 8 of 8 |
| Netbook, GMA 950 | intel-gma | Gen3 | 424 to 425 | 8 of 8 |
| M-P2BQPT, Radeon HD 7570 Turks (remote help) | ati | Evergreen/Northern Islands | 78 to 79 | 8 of 8 |
| M-KCC008, HD 2500 Ivy Bridge (remote help) | intel-gma | Gen7 (shares hsw_scanout and d3d_hsw) | 79 to 80 | 8 of 8 |

M-7V636C (RIVA 128ZX) was left out on purpose: its owner had just reported
1.7.0 problems and the machine's state was evidence
([issue](../issues/2026-11-21-riva128-owner-game-notes-0.59.0.md)). A
first run that included it was stopped before it staged anything there;
no `WININIT.INI` was left on any remote machine.

## Results

Every probe passes on every machine: V9XD32 in each mode the list gives
(the HD 4600 all four, the netbook DDI 6 and 5, the HD 7570 default and
16 bpp, the HD 2500 default), V9XGLP, V9XGLIDP (0 failures), V9XR3DP,
V9XWPRS, V9XFBCMP. The HD 4600 and the netbook changed no verdict from the
1.7.0 checks; the HD 7570 and the HD 2500 were not in them.

Two lines of the runner's V9XSNA row are not about this build:

- The HD 2500's "raised" is `[EngineClock] Result=raised` from a
  `V9XN5CLK.INI` the G96 left on that machine when it held a 9500 GT; the
  row takes the first `Result=` it finds.
- The netbook's new `LiveRegError no-control-window` is in the snapshot
  taken before the install (the runner reads cards before installing).

## What it says

The -ox list builds HALs that pass the release probes on Haswell, Ivy
Bridge, Gen3 and the Northern Islands Radeon. Not run: the RIVA 128ZX
(nvidia), 3dfx, Matrox, S3, SiS and the vbe package; games.

Gates: run-checks.ps1 from the clean commit; check-tree.ps1.
