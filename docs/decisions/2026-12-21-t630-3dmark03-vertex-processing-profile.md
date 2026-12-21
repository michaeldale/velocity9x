# Carrizo (t630): what hardware vertex processing would buy in 3DMark03

Date: 2026-12-21. Machine: HP t630 W9QI1ED7, GX-420GI, R7E Carrizo
`1002:9874`, Windows 98 SE, DirectX 9.0c, boot 21, `ati` package of
`f0942494-dirty` (the code of main `54f83b10`). Evidence:
[`docs/probe/t630-3dmark03-profile-2026-12-21/`](../probe/t630-3dmark03-profile-2026-12-21/).

## Question

Michael asked to look into hardware vertex processing on the LAN R7E. The
driver offers none: every engine but Haswell has no `draw_tnl`. The
Haswell T&L device is built and switched off
(`V9X_D3D_TNL_DEVICE_OFFERED` 0, `d3d_core.c`). `VertexShaderVersion` is
0, so DirectX 8 and 9 programs transform on the runtime's software vertex
processing. The 3DMark03 record said the game tests "are bound by it as
much as by the GPU"
([record](2026-12-20-carrizo-3dmark03.md)). That was not measured. This
measures it, to decide whether hardware vertex processing is the next
thing to build for this chip.

## Method

V9XPROF started 3DMark03 3.6.2 (Free, default run) and sampled its main
thread at about 1 kHz. The desktop was 1920x1080x32, as in the 287 run, and
was put back to x16 afterwards. The run was driven by
[`run.ps1`](../probe/t630-3dmark03-profile-2026-12-21/run.ps1). The score
window appeared after 12 minutes, showing **226** under the profiler (287
without it, 2026-12-20). The profiler's cost is the difference; recorded,
not compared. There were 773,494 samples. They were resolved with
`report-profile.ps1` against this build's `v9xhal.map`. The 9 MB `.BIN`
is not committed.

## Result

The runtime's vertex work is small. The driver's own CPU work is most of
the run.

| Module | Whole run | 360-450 s, the heaviest window |
|---|---:|---:|
| V9XHAL.DLL (this driver) | 57.9 % | 85.4 % |
| KERNEL32.DLL | 18.6 % | 2.0 % |
| 3DMARK03.EXE | 10.2 % | 0.6 % |
| D3D9.DLL (the runtime, its software vertex processing) | 4.2 % | 7.2 % |
| unknown (no module: where the runtime's generated vertex shader code would run) | 2.5 % | 3.8 % |
| MSVCR70, WINMM, the rest | 6.6 % | 1.0 % |

Every 30-second window from 360 s to 630 s has the HAL at 70-87 % and
D3D9.DLL at 5-7 %, with "unknown" at 3-4 % beside it
([timeline](../probe/t630-3dmark03-profile-2026-12-21/report-timeline.txt)).
The CP wait (`vi_cp`) is 0.1 % of the run. So the CPU is not waiting on
the GPU, and the driver itself is the bound.

In the heaviest window, the HAL's samples by nearest public symbol
([report](../probe/t630-3dmark03-profile-2026-12-21/report-360-450.txt)).
The profiler names statics by the public before them, so each row says
what the bucket really holds:

| Bucket | Share | What it is |
|---|---:|---|
| `d3d_vi_map!v9x_d3d_vi_gfx9_layout` | 15.2 % | the last public in `d3d_vi_map.c`, so these are the statics at the head of `d3d_vi.c` (`prepare`, `arena_copy`, `submit`, `draw`, `draw_shader`): per-draw state and the vertex arena copy |
| `d3d_ps!v9x_d3d_ps_wide_vertex` | 14.9 % | converting each runtime vertex to the wide shader vertex |
| `d3d_ps!v9x_d3d_ps_env` | 11.1 % | `ps_color` and `ps_word`, the statics `wide_vertex` calls per vertex |
| `d3d_ps11!v9x_ps11_parse` | 9.4 % | that function and `d3d_ps.c`'s leading `v9x_d3d_ps_float`; not split further |
| `d3d_dp2!v9x_dp2_fvf_color` | 6.9 % | FVF colour reads and the float conversions after it |
| `d3d_core!v9x_d3d_dp2_flush_pending` | 3.9 % | |
| `d3d_dp2!v9x_dp2_sized_point_quad` | 3.7 % | statics after it in `d3d_dp2.c` |

Per-vertex conversion (`wide_vertex` and its helpers, at least 26 %)
and per-draw staging (about 15 %) are most of the window. The runtime's
transform is about 11 % at most.

## What it means

- **Hardware vertex processing would remove at most about 11 % of this
  CPU's time in 3DMark03's heaviest tests, and 7 % over the run, from the
  runtime's side.** The runtime is not what holds the t630 back.
- **Its larger effect would be indirect.** With vertex buffers in video
  memory and a GCN fetch shader reading them, the driver would no longer
  convert or copy vertices. That is the 40 % or more above. But that needs
  the whole of hardware vertex processing first: DirectX 8/9 vertex and
  index buffers in video memory, declarations and streams, a VS 1.1/2.0 to
  GCN translator, a fixed-function vertex shader generator, and clipping
  on the GPU.
- **The same 40 % is reachable without it.** The software vertex
  processing path could hand the runtime's vertices to the GPU as they
  are: the fetch shader reads the runtime's stride and formats from the
  arena, and the CPU makes one bulk copy instead of a per-vertex
  conversion into the wide layout. That is a change inside `d3d_ps.c` and
  `d3d_vi.c`, and it helps every GCN chip and the Cezanne too.
- For DirectX 7 fixed function the runtime's T&L was 5.7 % and 9.8 % of
  3DMark 2001 SE on the same chip family
  ([batch cost](2026-11-18-gcn-batch-cost.md),
  [profile](2026-11-18-carrizo-3dmark2001se-profile.md)), and Haswell's
  T&L device lost to the runtime
  ([record](2026-10-27-haswell-tnl-step6-d3d-device.md)).

## What the evidence disputes

The 2026-12-20 record's line that 3DMark03's game tests are "bound by" the
runtime's vertex processing. On this machine the runtime's share is
7-11 %; the driver's per-vertex and per-draw work is 60-85 %.

## Not covered

- Only the main thread was sampled. On Windows 98 the runtime's software
  vertex processing runs on the calling thread, so this is not expected to
  hide it. Not checked.
- "unknown" was not resolved to an address range, so calling it the
  runtime's generated code is inferred.
- Exact functions inside the static buckets were not resolved with `wdis`
  listings.
- No other GCN machine was profiled, and the Cezanne's far faster CPU will
  give different shares.
