# GCN: copy only the constants a vertex shader reads: AquaMark 3 from 10735 to 12445

Date: 2026-12-26. Machine: HP t630 (R7E Carrizo `1002:9874`), Windows 98 SE,
boots 95 and 96. AquaMark 3 Basic, its score test: 1024x768x32, 4x
anisotropy, maximum details, vertical sync as installed. It follows
[the buffer pool](2026-12-26-gcn-buffer-pool-slots.md).

## Where the time went

V9XPROF, 390 s of the test on `5ca5944a`, 379,098 samples of the main thread:
V9XHAL.DLL 74.4 %, AQUAMARK.EXE 17.9 %.

| Share | What |
|---|---|
| 7.4 % | `v9x_vi_vs_constants` |
| 4.9 % | `v9x_d3d_vi_arena_copy` |
| 4.3 % and 2.4 % | `v9x_d3d_vi_map_shader_unit`, `v9x_d3d_vi_map_draw` |
| 3.5 % | `v9x_d3d_vi_ps9_prepare` |
| 3.2 % | `v9x_d3d_vi_reuse_matches` |
| 2.9 % | `v9x_vi_ps20_constants` |
| 2.8 % | `v9x_vi_pm4_redundant` |
| 2.0 % | `v9x_vi_cp_fence_dword`, waiting for the GPU |

The pool's three slow reads are gone from it.

## Two changes

- A changed constant had all 256 made again and copied to the arena, 4 KB.
  The generator now reports how many rows from c0 its code can read
  (`v9x_vi_vs_info.constants`), and only those are made and copied. A program
  that addresses them through a0 or aL still gets all 256.
- `v9x_vi_tl_draw` was cleared a byte at a time, once a draw and once a
  sampler. Now a dword at a time.

The host test fills every row past the reported count with junk before it
runs each program in the model, so a program that reads further fails.

## Result

| | Before | After |
|---|---|---|
| Score | 10735 | 12445 |
| GFX / CPU | 1227 / 4314 | 1452 / 4360 |
| Average | 10.74 fps | 12.45 fps |

One run each, neither with frames grabbed. The two changes were measured
together, not apart. In a separate run ten frames were grabbed, 450 apart:
the loading screen, seven lit scenes, all complete, and two dark ones with no
caption (frames 803 and 1253), taken to be the fades between scenes.

The generator is shared by the GCN engines. The other three have run it since
(below).

Checks: `run-checks.ps1`; V9XD9 158 of 158 and `/hwvs` 72 of 72 on the t630.

## On the R7 250

Clean build `1fe388d9`, which holds this change,
[the shader tables](2026-12-26-gcn-hwvp-shader-tables.md) and
[the buffer pool](2026-12-26-gcn-buffer-pool-slots.md); i5-4570, Windows 98
SE, boot 618.

- V9XD9 158 of 158, `/hwvs` 72 of 72.
- 3DMark03 completes: 3170, one run with ten frames grabbed, 900 apart. All
  ten look right. Every shader was kept and no buffer was refused. The 641
  `setrt-refused` lines are the kind explained in
  [the first 3DMark03 record](2026-12-07-r7-250-3dmark03.md).
- It was 2451 on 2026-12-24. The point list and cached buffer changes came in
  between as well, so the rise is not put down to any one of them.

AquaMark 3 is not installed there and was not run.

## On the R3E

The same build on the GX-412HC (Mullins, GCN 2, `1002:9854`), Windows 98 SE,
boot 83.

- V9XD9 158 of 158, `/hwvs` 72 of 72.
- 3DMark03 completes: 1742, one run with eight frames grabbed, 600 apart; 1494
  that morning on `0232c434`. Five frames are scenes, from all four game
  tests, and look right; the other three are a loading screen and two of its
  wipes. Every shader was kept and no buffer was refused.

The water of Game Test 4 is smeared in a strip along the right and bottom
edges, here and on the R7 250. The HD 4600 draws the same strip in
[its frame of 2026-12-11](../probe/haswell-3dmark03-2026-12-11/), so it is
taken to be the program's own. AquaMark 3 was not run here.

## On the Cezanne

The same build on M-VEYK4N (Ryzen 9 5900HX, GCN 5), Windows 98 SE, boot 324.

- V9XD9 158 of 158, `/hwvs` 72 of 72.

Later that day its owner ran AquaMark 3 themselves, on `e97c11bc` (boot 328,
these changes plus the copy ring fix), and left the results on the machine
([summary](../probe/cezanne-aquamark3-2026-12-26/Summary.txt)):

| Score | GFX | CPU | Average | Lowest | Highest |
|---|---|---|---|---|---|
| 19892 | 2034 | 46192 | 19.89 fps | 6.65 | 60.04 |

One run at 1024x768x32, no antialiasing, 4x anisotropic filtering, very high
detail. "It's looking good", by the owner's account. We saw the score page and
no frame of the scenes. There is no AquaMark 3 run on this machine from before
the changes. 3DMark03 was not run.
