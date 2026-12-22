# HD 4600: where 3DMark03's CPU time goes, and what hardware vertex processing could take

Date: 2026-12-22

Status: **measured on one machine, one run.** The i5-4570 (HD 4600,
8086:0412), boot 567, main `aea721d8`'s whole intel-gma set. Evidence:
[`../probe/haswell-3dmark03-profile-2026-12-22/`](../probe/haswell-3dmark03-profile-2026-12-22/).

## Question

Michael asked what hardware vertex processing for DirectX 9 would take on
the HD 4600. It needs a vs_1_1/2.0 translator for the EU, 256 constants
with relative addressing, vertex fetch and clipping. This run sizes what
it could remove first, as the
[t630's profile](2026-12-21-t630-3dmark03-vertex-processing-profile.md)
did there.

## Method

3DMark03 3.6.2 (Free, default run) started by V9XPROF, its main thread
sampled at about 1 kHz; 598,735 samples. Functions, statics included,
come from the build's map (`groups.py`) and are grouped by name: per
vertex (or triangle), per draw, waits. The grouping is by name, so a
function that does both kinds of work falls wholly in one. The score
window came after 9.7 minutes: 818 under the profiler (recorded, not
compared).

## Result

| Group | Whole run | 300-360 s | 450-510 s |
|---|---:|---:|---:|
| driver, per vertex | 38.7 % | 64.2 % | 66 % |
| driver, per draw and the rest | 17.3 % | 20 % | 14 % |
| KERNEL32 | 11.7 % | 1.1 % | 1.2 % |
| flip wait | 10.4 % | 1.8 % | 3 % |
| GPU wait | 9.1 % | 4 % | 3 % |
| program and C runtime | 6.6 % | 0.7 % | 3 % |
| D3D9.DLL (its software vertex processing among it) | 3.2 % | 5.3 % | 5.5 % |
| no module (where its generated vertex code would run) | 2.3 % | 3.0 % | 4.0 % |
| the frame grabs | 0.7 % | 0 | 0 |

**The runtime's vertex processing is at most 5.5 % of the run. The
driver's handling of its output is 38.7 %.** The driver converts each
vertex the runtime has transformed (`wide_vertex`, `ps_word`,
`fvf_color`, the corner cache), expands every index into three whole
vertices a triangle, tests each triangle against the guard band and
writes all three into the batch (`v9x_d3d_hsw_draw_shader` 8.0 %,
`_draw_shader9` 5.8 %, `_guard` 2.9 %). Haswell has no
`draw_shader9_fetch`, the in-place path GCN got in step 3 of
[its plan](../plans/ati-gcn-hardware-vertex-processing.md).

One window (510-540 s) is the GPU's: 59.3 % in the GPU wait.

## What follows

- **Reading the runtime's vertices in place comes first.** It addresses
  the 38.7 % and needs no shader translator: the vertices are already
  transformed, the vertex fetch reads the runtime's own layout, and the
  application's indices are used as they are. The translator, the 256
  constants and the fixed-function programs address the other 5.5 % at
  most, and need the same fetch underneath.
- These shares are ceilings on CPU time, not predicted gains. Copying the
  runtime's buffers for the GPU keeps part of the cost, and the GPU, the
  flip wait and the program take over as the bound. On the t630 the same
  step moved little until other per-draw costs were cut
  ([record](2026-12-21-gcn-hwvp-step3-fetch-wired.md)).

## Also seen

- **Boot 566's timer was dead** ("Timer hardware not found"): the known
  one reset in ten on this machine
  ([record](2026-12-19-4570-reset-can-leave-the-multimedia-timer-dead.md)).
  VCPERIOD said "timer not answering"; boot 567, "timer works"
  (`VCPERIOD.TXT`).
- Main's new execute-buffer table, handed to DirectDraw with no callback
  flagged on cards that do not place buffers, ran on such a card for the
  first time: V9XD32 passes at DDI 5, 6, 7 and the default, and every
  release probe passes (`release-checks-boot566.md`).
- The frames grabbed are whole (`grabs.png`); the tenth is black,
  after game test 2's loading screen, and was not explained.
