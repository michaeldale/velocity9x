# The GCN buffer pool's 1,024 slots were too few for AquaMark 3: 6472 to 10735

Date: 2026-12-26. Machine: HP t630 (R7E Carrizo `1002:9874`), Windows 98 SE,
boots 94 and 95. AquaMark 3 Basic, its score test: 1024x768x32, 4x
anisotropy, maximum details, vertical sync as installed. It follows
[the shader tables](2026-12-26-gcn-hwvp-shader-tables.md).

## Where the time went

V9XPROF, 440 s of the test on `86f21b1f`, 431,928 samples of the main
thread:

| Share | What |
|---|---|
| 15.2 % | `v9x_d3d_vi_arena_bytes`, copying a draw's vertices |
| 5.9 % and 5.9 % | `v9x_vp_index_span`, `v9x_vp_index_rebase`, reading its indices |
| 5.1 % | `v9x_vi_vs_constants` |
| 3.5 % | `v9x_d3d_vi_arena_copy`, tables and code |
| about 2 % | waiting for a GPU fence |
| 12.9 % | AQUAMARK.EXE |
| the rest | spread, none above 3.1 % |

The first three stand at one instruction each, at or after the load: memory
the CPU reads slowly. The GPU, half the main thread's time on 2026-12-24
with the wrong picture, is no longer what it waits for.

162,883 draws of 8.75 million took that path (`vb-draws`, last figure:
indices not placed). The pool had refused 102 buffers, all for want of a slot
(`vb-pool`, 0066 in the second figure's high half). A refused one goes to
DirectDraw's video memory, and every draw of it is read back by the CPU and
copied.

## Fix and result

4,096 buffers and 8,192 blocks, about 300 KB of tables. A buffer is found
from its handle, so more slots do not slow a draw.

| | Before | After |
|---|---|---|
| Score | 6472 | 10735 |
| GFX / CPU | 702 / 4141 | 1227 / 4314 |
| Average | 6.47 fps | 10.74 fps |
| Buffers refused | 102 | 0 |
| Draws read in place | 98 % | all 7,036,790 |

One run each. The first had ten single frames grabbed from it, which cost it
a little; the second was left alone.

The table is the core's; only the GCN engines place buffers. Run on the t630
only. The pool's memory is 64 MiB there and none was refused for space.

Checks: `run-checks.ps1`; V9XD9 158 of 158 and `/hwvs` 72 of 72 on the t630.
