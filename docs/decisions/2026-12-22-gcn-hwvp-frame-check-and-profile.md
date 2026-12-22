# GCN hardware vertex processing: the frame check, and where the time goes

Date: 2026-12-22

Status: **measured on one machine.** The t630 (W9QI1ED7, GX-420GI,
Radeon R7E 1002:9874), boots 60-64, main `be070fac` to `8e5e2647`
(each install's package built by the gate just before its commit, the
same sources). Evidence:
[`../probe/gcn-hwvp-frame-check-2026-12-22/`](../probe/gcn-hwvp-frame-check-2026-12-22/).
Follows [the claim record](2026-12-21-gcn-hwvp-claim-first-3dmark03.md).

## Why

After `df4d37a3` every 3DMark03 shader draw reached the GPU, and no
frame had been seen. Fullscreen Direct3D is black to the agent's
screenshot, so the frames were taken with V9XTRACE's grab
(`-grab:<interval>x10`, the front buffer at a flip).

## What the frames showed

| Build | Grabs | What they show |
|---|---|---|
| main `be070fac`, every 200 flips | `grabs-be070fac-every200.png` | game test 1 and 2 drawn (bombers, smoke, flak, skinned characters); 4 of 10 entirely black; no HUD |
| same, every 50 flips from the start | `grabs-be070fac-every50.png` | 9 black, then game test 1 with no HUD |
| branch `gcn-hwvp-noclaim-control` `1e88c1e7` (claim withheld, software vertex processing), every 50 | `grabs-control-noclaim-every50.png` | "Loading Game Test 1" screens, the dot transition, game test 1 **with** its HUD |
| main `8a599855` | `grabs-8a599855-every50.png` | as `be070fac`: still black, no HUD |
| main `8e5e2647` | `grabs-8e5e2647-every50.png` | **as the control**: loading screens, transition, HUD (FPS 28) |

So the black frames were a fault of the GPU path, not 3DMark loading.

## The two faults

1. **Untextured fixed-function stages drew black** (`8a599855`). A new
   V9XD9 `/hwvs` row, an untransformed fixed-function quad with no
   texture (`HwvsFf`), drew FF000000. The stages' pixel program sampled
   stage 0 whether or not a texture was bound, and the engine's unbound
   sampler reads (0, 0, 0, 1), the shader rule; fixed function reads a
   missing texture as white. Fixed: those stages read c2 = (1, 1, 1, 1).
   This did not change 3DMark's frames.

2. **The GPU's fixed function never saw the application's transforms,
   lights or material** (`8e5e2647`). A V9XD9TR trace of 3DMark's first
   frames (the proxy now logs its first 15,000 device calls with
   arguments, matrices and declaration elements;
   `V9XD9TR-first-frames.txt`) showed the loading draw: fixed function,
   POSITION FLOAT3 and TEXCOORD0 FLOAT2 in pixels, world and view the
   identity, the projection rows (1/512 0 0 0), (0 -1/384 0 0),
   (0 0 1 0), (-1 1 0 1), SELECTARG1(TEXTURE). `/hwvs` rows ruled out,
   one by one: texture format and size (X8R8G8B8 and A8R8G8B8 at 1024 x
   1024), fans, an indexed list from a dynamic vertex buffer at base
   vertex 12, a DISCARD lock. The same draw through that projection
   (`HwvsFfOrtho`) drew nothing, and a host test (`test_ff_ortho`) put
   the recorded state's constants right. The cause: SETTRANSFORM,
   SETLIGHT, CREATELIGHT, SETMATERIAL, VIEWPORTINFO and ZRANGE are
   DirectX 7 records, which the DP2 walker hands to the DX7 sink, never
   the DX8/9 sink that feeds the VP state. Every GPU fixed-function draw
   since step 6 ran with identity transforms and default lights. Tests
   with identity matrices (all the earlier ones) could not show it.

After both: all 15 `/hwvs` rows PASS (`V9XD9-hwvs-8e5e2647.TXT`; before
the second fix `HwvsFfOrtho` drew blue, `V9XD9-hwvs-before-ortho-fix.TXT`),
V9XD9 158 / 0, and 3DMark03's frames match the control. Scores, with
the profiler and grabs running (recorded, not compared): `be070fac`
1286, `8e5e2647` 1302.

Not checked: lit fixed-function draws against the software path (3DMark03
draws its scenes with shaders), point sprites' orientation, lines.

## Where the time goes

V9XPROF on 3DMark03's main thread, ~711,000 samples a run, exact
functions resolved through the build's objects
(`profile-*-by-function.txt`). `8e5e2647`:

| | Share |
|---|---|
| V9XHAL.DLL | 61.5 % |
| KERNEL32 (10.9-8.8 % at one address after a VWIN32 call: a wait) | 13.1 % |
| 3DMARK03.EXE, MSVCR70, MSVCP70 | 17.7 % |
| WINMM, D3D9 | 6.0 % |

Within the HAL:

| Cost | Share | What it is |
|---|---|---|
| copying vertex streams to the arena each draw (`v9x_d3d_vi_arena_bytes`, `_copy`) | 12.1 % | the buffers stay in system memory (Phase 0: no route to driver memory); each draw copies what it reads |
| compaction (`v9x_vp_compact`, `v9x_d3d_vs9_compact`) | 9.2 % | reading the indices again and copying the named vertices, for draws whose span is wider than their indices |
| index reading (`v9x_vp_index_span`, `_rebase`) | 8.9 % | 15.7 % before `be070fac`'s tight loops |
| flip waits (`v9x_eg_scanout_live`, `v9x_eg_flip_pending`) | 12.0 % | polling for the pending flip, two MMIO reads a pass |
| the grab itself (`frame_grab`) | 2.1 % | this measurement only |

So about 30 % of the main thread is the CPU handling vertex and index
data per draw, because the buffers live in system memory, and about a
fifth is waiting (flips and the KERNEL32 wait). The plan's goal, "no
per-vertex CPU work on the hardware path", is not met: it needs the
buffers where the GPU can keep them between draws, and Phase 0 found no
route for the runtime's buffers into driver memory.

## State left on the t630

Boot 64 runs main `8e5e2647`'s code. The desktop is back at
1920x1080x16, and 3DMark03 is closed. `C:\Program Files\Futuremark\
3DMark03\d3d9.dll` is a byte-identical copy of the system's
`D3D9.DLL` (the trace proxy was overwritten with it, SHA-256 checked;
nothing deleted, as the guests' rule has it).
