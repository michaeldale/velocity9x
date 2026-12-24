# Hardware vertex processing on GCN 1: the R7 250 runs it

Date: 2026-12-24

Status: **measured on one card.** The i5-4570 (W9QI5A83) with the Radeon
R7 250 (Oland XT, `1002:6610`), boots 600-609, the working tree on
`c45a4d83` (builds named dirty). The Oland FirePro and `6611` rows share
the code and have not run it. Evidence:
[`../probe/oland-hwvp-2026-12-24/`](../probe/oland-hwvp-2026-12-24/).
Step 10 of [the vertex plan](../plans/ati-gcn-hardware-vertex-processing.md),
for the Oland.

## What was built

- **The shader rewrite takes vertex shaders.** The generators write GCN 3
  words; `cik_shader.c` turns them into GCN 1's. It now also maps the
  buffer loads (MUBUF) and three ALU operations the vertex programs use,
  checked against LLVM's tables. A scalar load past 1,020 bytes does not
  fit GCN 1's instruction, so its offset goes through a scratch register
  (`s_movk_i32`, then the load). The new function
  `v9x_si_vertex_from_vi` is external. Host tests put every translated
  program through the rewrite whole.
- **Resident buffers.** BAR0's map grows from 128 to 192 MiB, the top 64
  for vertex and index buffers, as on the Carrizo.
- **The draws.** The Oland's engine table gained the fetch and vertex
  shader draws and the buffer ops, which is what makes the DirectX 9 caps
  offer hardware vertex processing with vertex shader 2.0.

## A draw lost now and then

The first full V9XD9 on the new build failed one row, `Sampler9PsAniso`:
the pixel was still the clear colour. Eight repeats passed. A new V9XD9
mode, `/lost`, counts instead of asking once: 2,000 passes of clear, one
quad, read back (LostOne), and grids of 12,288 quads (LostGrid), on a
software and a hardware vertex processing device.

| Build | LostOne: missing, wrong colour | LostGrid: missing |
| --- | --- | --- |
| main `c45a4d83`, 6 runs, software only | 0, 0 of 12,000 | 0 of 442,368 |
| new, 4 runs | 15, 4 of 16,000 | 1 of 589,824 |
| new with the fix, 8 runs | 0, 0 of 32,000 | 0 of 1,179,648 |

**Cause: the DirectX 9 runtime does not lock its buffer for every write.**
It locks the buffer behind `DrawPrimitiveUP` once and appends to it draw
after draw: 279 locks for 302,912 draws in the log. The driver asked for a
shader-cache sync only at a lock, so new vertices could share a cache line
the GPU had fetched with the draw before. In all 7 device runs with a
missing draw the first was at the second pass, whose vertices share a line
with the first's. That fits a stale line, and so does a wrong colour, since
the colour changes every pass.

**Fix:** the first draw of each `DrawPrimitives2` call that reads a
resident buffer makes the sync due (`d3d_vbres.c`). What a call draws was
written before the call.

Main never showed it on this card because it copied every vertex. The
Carrizo has the same code and the same gap since 1.11.0. Its fence
invalidates the caches at the end of the pipe, where GCN 1's sync runs
before the fence event, which may be why it was not seen there; the t630
was offline, so `/lost` has not run on it.

A race in flushing the CPU's writes to memory was suspected first. That
path is unchanged and the misses are gone, so it was not the cause.

## Results with the fix

- V9XD9: 158 rows pass, none fail.
- V9XD9 `/hwvs`: 56 pass, none fail. New row `HwvsConst`: a `vs_1_1`
  reading c92-c95 draws right, so the scratch-register load's offset is in
  bytes, which LLVM's sources do not say.
- 3DMark03 completes: 2451 (1104 on this card before, vertices on the
  CPU; recorded, not chased). 1,235,250 vertex shader and 49,611
  fixed-function draws ran on the GPU, none refused. Grabbed frames of
  Game Tests 2 and 3 and CPU Test 1 look right. Game Tests 1 and 4 were
  not looked at.
- `run-checks.ps1` passes.

## The machine stopped once

The first 3DMark03 run stopped the machine about 200 seconds in, with no
fault record from the driver. Michael was moving a monitor between
machines at the time, and the t630 went down too. The second run, the
same build with the monitor left alone, completed. One clean run does not
clear the new code. The monitor is
[its own issue](../issues/2026-12-24-ati-machines-stop-when-the-monitor-is-moved.md).

## Not run

3DMark 2001 SE, any game, V9XD9 at 32 bpp on this build.

## Run later the same day

The runs listed above, and Game Tests 1 and 4, which had not been looked
at. They found a fault in this work.

- **Game Test 4 drew a rock black.** A vertex shader's colours were not
  held to 0..1. Fixed and checked on boot 612:
  [the issue](../issues/2026-12-24-gcn-hwvp-colour-not-clamped.md).
- Game Test 1's grabbed frames look right.
- V9XD9 at 32 bpp, before that fix: 158 rows pass, `/hwvs` 56, `/lost`
  none missing and none wrong. After it, at 16 bpp: 158 and 68 (12 new).
- 3DMark 2001 SE completes. Every scene draws, and the Nature trees have
  their leaves in every frame grabbed. Its score, 1814, was taken with
  frames being grabbed.
- UT2004 demo: a `dm-rankin` botmatch ran to its end and closed itself
  with no error; the grabbed frames look right.
- The machine did not stop again in seven 3DMark03 runs with the monitor
  left alone. Moving it during a run is still to be tested.

2001 SE and UT2004 ran before the colour fix and were not repeated.
