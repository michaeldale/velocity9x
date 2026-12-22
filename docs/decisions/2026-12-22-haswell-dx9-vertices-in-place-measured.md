# HD 4600: DirectX 9 vertices drawn in place, measured

Date: 2026-12-22

Later the same day: the depth cut was built, and the black areas below were
found in the driver from before this change too
([record](2026-12-22-haswell-depth-and-band-cut-in-place.md)).

Status: **works on one machine.** The i5-4570 (HD 4600, 8086:0412), boots
571-575, builds `1c123302-dirty` (this change, before its commit). Plan:
[haswell-dx9-vertices-in-place.md](../plans/haswell-dx9-vertices-in-place.md).
Evidence:
[`../probe/haswell-vertices-in-place-2026-12-22/`](../probe/haswell-vertices-in-place-2026-12-22/).

## What was built

- **The arena.** A full 32 MiB texture pool keeps its last 4 MiB from
  DirectDraw's heap 1. The 16-bit side publishes 28 MiB and the HAL infers
  the arena from that size, so the shared record did not change. No other
  Haswell row publishes a pool, so only the 0412 has an arena.
- **No ring.** The plan's step 2 asked for an allocator. The pipeline never
  has more than one batch outstanding, and each of its two slots is waited
  for before it is written, so each slot simply has half the arena, 2 MiB.
- **Without an arena** a draw uses its slot's own 24 KiB and the core
  halves larger ones.
- **The entry**, `v9x_d3d_hsw_draw_shader9_fetch`: one copy of the
  vertices, scanned on the way for the guard band and the depth cut, then
  one indexed 3DPRIMITIVE. The old path and this one share their state,
  kernel and submission code.
- **ps_1_1 in a DirectX 9 context** is built by `hsw_ps20.c`. All of the
  1.1 translator's test shaders were run through it in the EU model and
  match the interpreter.
- `palette16.c` moved to LEAFCODE in the intel-gma family: `_TEXT` had gone
  11 bytes past its budget.

## Results

| Check | Result |
|---|---|
| `run-checks.ps1` | passed |
| Release probes, boot 571 | 9 of 9 runs exit 0, 9 of 9 files installed |
| V9XD9, boot 571 | PASS, 158 rows; 92 draws in place, one sent back for its depth |
| Free texture memory (V9XD32) | `03D00000` before, `03900000` after: 4 MiB less |
| 3DMark03, vsync on | completes: 1469 under V9XPROF (boot 574), 1330 with grabs over the whole run (boot 575). Recorded, not compared |

**The arena is really used.** The largest draw taken in place was 2,086,020
bytes and the smallest refused as too large 2,080,080 plus its indices,
which is the 2 MiB half; the slot's own area holds 24 KiB.

**Where the main thread's time goes** (`groups.py`, the same grouping as
[this morning's](2026-12-22-haswell-3dmark03-vertex-profile.md)):

| Group | Before | After |
|---|---:|---:|
| driver, per vertex | 38.7 % | 15.3 % |
| driver, per draw and the rest | 17.3 % | 24.5 % |
| of which the new vertex copy | - | 8.3 % |
| GPU wait | 9.1 % | 14.7 % |
| flip wait | 10.4 % | 12.8 % |
| D3D9.DLL and its generated code | 5.5 % | 12.5 % |

The copy is grouped with "per draw" only by its name. Counted as vertex
work, that work went from 38.7 % to 23.6 %.

**Draws in the profiled run:** 1,675,979 in place. Sent back:

| Reason | Count |
|---|---:|
| a depth outside [0, 1] under the depth cut | 531,604 |
| too large for 2 MiB (each halving counts again) | 84,046 |
| past the guard band | 55,083 |
| index span or count past the core's limits (also halved) | 13,330 |

So the depth cut is now the main reason the old path still runs. A cut made
by the GPU is the next step for this work.

**Frames.** Game test 1's five frames show the same scenes as this
morning's, with no fault seen. Ten grabs spread over the run show every
game test, CPU test 2's loading screen and the ps_2_0 test
(`whole-run-frames.png`), with no stray geometry seen.

**Two frames have solid black, hard-edged areas:** the railing and the
nearest gun in game test 2 (frame 898), and part of the rock behind the
troll (frame 565, a 640x480 test). They could be the stencil shadows both
scenes draw, or a fault. There are no earlier-driver frames of these scenes
to set beside them, so this is open. No pixel comparison was made of
3DMark03.

## Not established

- Any other DirectX 9 program on the HD 4600.
- The path without an arena in a game: only V9XD9-sized draws would fit
  it, and step 0 drew from that memory.
- Whether the lost 4 MiB cost anything: see
  [the texture memory review](2026-12-22-hd4600-texture-memory-review.md).

## The dead timer is more common than recorded

Boots 571, 572 and 573 all came up with WINMM's timer dead and 574 was
right. Of the last eight readings in `VCPERIOD.TXT` (undated) five are dead.
The [record](2026-12-19-4570-reset-can-leave-the-multimedia-timer-dead.md)
says about one reset in ten. Nothing here explains the difference.
