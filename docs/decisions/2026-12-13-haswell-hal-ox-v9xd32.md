# HD 4600: the -ox HAL passes V9XD32 in all four modes, as the baseline does

Date: 2026-12-13

Follows [2026-12-13-haswell-hal-ox.md](2026-12-13-haswell-hal-ox.md),
which left V9XD32 on the `-ox` variant owed. Same machine (the i5-4570,
HD 4600), the same two HALs (baseline e50ba1fa-oxbase, SHA-256
5178A46D...; variant e50ba1fa-oxtest, 8E47C8B3...), each installed alone
by WININIT rename and `reset` with its hash matched. Evidence:
[hsw-hal-ox-2026-12-13/v9xd32-base/](../probe/hsw-hal-ox-2026-12-13/v9xd32-base/)
and [v9xd32-ox/](../probe/hsw-hal-ox-2026-12-13/v9xd32-ox/).

## Runs

V9XD32 (build b5fb33fb, `C:\V9XREL`) in the four modes the release
runner's HD 4600 entry lists, on the baseline at boot 490, then on the
variant at boot 491; the baseline went back at boot 492.

| Mode | baseline | -ox variant |
|---|---|---|
| default | PASS, 0 FAIL rows | PASS, 0 FAIL rows |
| `/ddi7` | PASS, 0 FAIL rows | PASS, 0 FAIL rows |
| `/ddi6` | PASS, 0 FAIL rows | PASS, 0 FAIL rows |
| `/ddi5` | PASS, 0 FAIL rows | PASS, 0 FAIL rows |

Every run exited 0 and no `/ddiN` run found a stale DDI setting left
behind (`DdiPrevious=(none)`).

## What it says

On the HD 4600 the `-ox` variant draws what the baseline draws, in every
mode V9XD32 checks. Not covered: any other engine, though seven of the
variant's files (`ddhal_core`, `d3d_fog`, `d3d_place`, `d3d_handles`,
`d3d_tnl`, `d3d_raster`, `d3d_select`) are shared by all of them; the
OpenGL and Glide probes; games. The `-ox` list change stays uncommitted
until the other engines have run it.

Gates: none needed (record only); `check-tree.ps1`.
