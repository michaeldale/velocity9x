# HD 4600: Open Watcom's -ox on the HAL's Haswell and shared files cuts DB3D's CPU rows by about 10 %, and moves 3DMark 2000 not at all

Date: 2026-12-13

Machine: the i5-4570 (HD 4600, `8086:0412`), boots 488 to 490, desktop
1024x768x16, `[Velocity9x] VSync=0`. Only `V9XHAL.DLL` was swapped, by
WININIT rename and `reset`, over the intel-gma set the 1.7.0 checks left
(b5fb33fb); each install's SHA-256 matched. The machine was left on the
baseline HAL. Evidence: [hsw-hal-ox-2026-12-13/](../probe/hsw-hal-ox-2026-12-13/).

## Why

An outside suggestion said to build the 32-bit DLLs with GCC because Open
Watcom "is not up to current standards" in optimisation. Before that
comparison means anything: `build-ddraw-hal-dll.ps1` compiles 22 of the
HAL's 232 objects with `-ox` (the Mach64, Rage II and Rage 128 paths, the
Direct3D core, DP2 walker, state, clip, cull and records) and the other
210 with Watcom's optimiser off. So the first question is what Watcom's
own optimiser does on the paths that run.

## The two builds

Both from the same tree (main e50ba1fa), differing only in the `-ox` list:

| HAL | Build id | -ox objects | Size | SHA-256 |
|---|---|---|---|---|
| baseline | e50ba1fa-oxbase | the 22 above | 1,744,384 | 5178A46D... |
| variant | e50ba1fa-oxtest | the 22, plus `d3d_hsw`, `d3d_hsw_map`, `hsw_3d`, `hsw_pipe`, `hsw_vs`, `hsw_ps11`, `hsw_ps20`, `eng_hsw`, `ddhal_core`, `d3d_fog`, `d3d_place`, `d3d_handles`, `d3d_tnl`, `d3d_raster`, `d3d_select` | 1,751,552 | 8E47C8B3... |

The variant compiled with `-wx -we` and no new warning, and the host tests
passed. `ddhal_core`, `d3d_fog`, `d3d_place`, `d3d_handles`, `d3d_tnl`,
`d3d_raster` and `d3d_select` are shared by every engine; only the HD 4600
ran the variant.

## Runs

Per HAL, in this order on one boot: 3DMark 2000's default benchmark under
V9XPROF for a fixed 253-255 s window from its start (the Helicopter game
test), with V9XTRACE snapshots around it; then dispbench (DBCAPS, DBDD,
DB3D at DirectX 7, DB3D8 at DirectX 9) at 640x480x16 and x32, with the
dispbench checkout as it was (`-AllowDirty`, results outside its tree).

A first baseline attempt was lost: the NETGEAR wireless utility opens a
window after every reset, took focus, and 3DMark reported "Benchmark
Aborted!". The runner now closes that window first.

## What the profile says (3DMark 2000, baseline)

| Where | Share of samples |
|---|---:|
| V9XHAL in all | 75.8 % |
| `hsw_scanout`: the flip-pending polls | 53.6 % |
| `d3d_hsw.c` `v9x_d3d_hsw_wait_rcs_polled` / `wait_slot` (reported under `d3d_nv34_map!v9x_d3d_nv34_map_draw2_`, the public before them; placed with wdis) | about 11 % |
| `eng_hsw`'s statics (reported as `si_shader`) | 1.3 % |
| `d3d_core` draw (already -ox) | 1.4 % |
| `hsw_3d` emit, `ddhal_core`, `d3d_fog` | 0.9, 0.3, 0.2 % |

The run is held at the refresh: 13,322 flips in 253 s, with 288,489 Flip
calls refused while a frame was still pending. Almost all of the HAL's
time is waiting for the display or the render ring; the code the variant
optimises is about 2 % of the samples.

## Results

| | baseline | -ox variant |
|---|---:|---:|
| 3DMark 2000 window: flips | 13,322 | 13,469 |
| DrawPrimitives2 calls | 1,163,388 | 1,169,874 |
| HAL share of samples | 75.8 % | 75.5 % |

The 1 % in flips is inside what a refresh-bound run can vary by; one run
each, not repeated.

DB3D and DB3D8, every timed row present in both runs
([db3d-compare.txt](../probe/hsw-hal-ox-2026-12-13/db3d-compare.txt)):

| Tool, depth | CPU rows (cycles a triangle, call or state change): median change, range | Fill rows (cycles a pixel) |
|---|---|---|
| DB3D, 16 bpp | -10.0 %, -14.9 % to +0.2 % (97 rows) | -0.0 % |
| DB3D, 32 bpp | -10.3 %, -16.1 % to +0.9 % (97 rows) | -0.0 % |
| DB3D8, 32 bpp | -7.4 %, -12.8 % to +5.6 % (95 rows) | -0.0 % |

The largest drops are in the batch and submit rows: TriBatch.32.V32 451 to
384 cycles a triangle, TriBatch.512 558 to 487, TriSubmit.VertexBufferDriver
573 to 503. The rows that did not move are the ones bound by something
else: the flips (held at the refresh), StateChange rows that wait for the
engine, texture uploads. One run each; the uniform direction across about
290 CPU rows and none in the fill rows is why I read it as the compiler,
not noise, but it has not been repeated.

## What did not run, and what died

- **V9XD32 did not run on the variant.** The command after the reset was
  dropped (the agent's known first-call drop) and the report fetched was an
  older partial one. DB3D's own pixel checks passed (`verified=yes` on
  every row) and DB3D completed at both depths on the variant, but V9XD32 is
  the gate and it is owed.
- **Tool deaths, both builds:** DB3D8 at 16 bpp died on both (in the
  baseline at `Test.Clear.Target`). On the baseline DB3D at 16 bpp died in
  its last correctness group (`Test.Cube.Inside.None`, after every timed
  row) and DB3D8 at 32 bpp died; both completed on the variant. Not looked
  into; one run each cannot say whether either build is the cause.
- No other engine ran the variant, though seven of its files are shared.

## What it says

- Watcom's `-ox` is worth about 10 % of the HAL's CPU time per triangle on
  the Haswell path, measured. A GCC comparison would have to start from an
  optimised Watcom build, not from today's mostly unoptimised one.
- On this machine and benchmark the HAL's CPU time is not what limits the
  frame rate: 3DMark 2000 is held at the refresh, and the HAL spends its
  time waiting. The gain matters where the CPU is the limit: slower CPUs,
  vsync off, high batch counts.
- Making it the default needs: V9XD32 on the variant here, then the shared
  files' engines through `run-release-checks`, because the build script's
  own comment keeps every other file at "the code generation its hardware
  measured".

Gates: `build-host.ps1` on the variant; `check-tree.ps1` for the record.
The `-ox` list change is not committed.
