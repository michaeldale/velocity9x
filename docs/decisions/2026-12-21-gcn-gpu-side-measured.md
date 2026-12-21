# GCN on the t630: the GPU side measured; indexed in-place draws drew nothing

Date: 2026-12-21. Machine: HP t630 (R7E Carrizo `1002:9874`, 6 CUs, GPU
pinned at 480 MHz), Windows 98 SE, DirectX 9.0c, desktop 1920x1080x16,
boots 34 and 35. Follows
[the 3DMark03 profile](2026-12-21-gcn-3dmark03-profile-after-fetch-and-ps11.md),
which asked where the GPU's time goes. Evidence:
[`docs/probe/gcn-gputime-2026-12-21/`](../probe/gcn-gputime-2026-12-21/).

## Method: V9XD9 `/gputime`

A 1024x768 back buffer, 16 bpp. Pre-transformed quads under a ps_2_0 go
the in-place path. Each test times two things:
- the draw calls' return: the CPU's submission;
- a read lock of the back buffer afterwards: the wait for the GPU.

Each test ends by reading a pixel.

| Test | Work |
|---|---|
| ListFill / FullFill | 30 full-screen quads (23.6 M pixels), `mov oC0, c0`; as a list, then as a strip |
| ListAlu / FullAlu | the same with 64 arithmetic instructions (61 `mad`s) |
| SmallFill / SmallAlu | 2,000 strips of 8x8 pixels, one draw each |

Michael asked whether DispBench could do this instead. Its DB3D is
DirectX 7. It measured this chip at 480 MHz on 2026-12-13: flat fill
about 1.5 CPU cycles per pixel, fill rows 4-23 % faster than at 200 MHz
([record](2026-12-13-carrizo-sclk-dpm-phase2.md)). It cannot reach ps_2_0
or the DX9 in-place path, which is where 3DMark03's slow tests live. Not
run here: DB3D was not found on the t630.

## Found first: indexed in-place draws drew nothing (boot 34)

The first runs' pixels did not change:
- The 30 full-screen ALU strips left the fill colour (`FF8040B8`) where
  the ALU colour (`FF502430`) belonged.
- The small strips drew nothing.
- Lists drew right.
- `dx9-fetch` counted all 4,060 draws as drawn.

A strip goes in place as an indexed draw. `v9x_d3d_vi_draw_shader9_fetch`
set `index_low` but never `index_high`, which `map_draw`'s cleared state
left 0, so the GPU read its indices from the wrong 4 GiB.
`v9x_d3d_vi_draw_indexed` sets it to the target's high half; the fetch
draw now does the same.

**Every indexed in-place draw since c23989ce drew nothing.** That covers
strips, fans and indexed lists under PS 2.0/3.0, and since 266c7624 under
ps_1_1 too. V9XD9's 158 rows passed throughout because its shader rows
are lists. The 3DMark03 runs of boots 32-34 (274, 277, 292) drew with
those draws missing; they are not measurements of a working driver.
Neither commit was pushed or released.

## Measured after the fix (boot 35, becf602b, two runs)

V9XD9 passes all 158 rows again. Every `/gputime` pixel is the colour
its shader writes.

| Test | CPU submit | GPU wait | Rate |
|---|---:|---:|---|
| ListFill | 31-32 us | 13.3-13.4 ms | 1.77 Gpx/s |
| FullFill (strip) | 28 us | 14.5-14.6 ms | 1.62 Gpx/s |
| ListAlu | 0.12-0.78 ms | 107.7-109.4 ms | 0.22 Gpx/s at 64 instructions |
| FullAlu (strip) | 28 us | 107.3-110.2 ms | the same |
| SmallFill | 40.4-40.7 ms | 13.7 ms | **20 us of CPU a draw** |
| SmallAlu | 60.9-64.4 ms | 2.0 ms | **31 us of CPU a draw** |

Against the hardware:
- **Fill:** 1.77 Gpx/s is 46 % of 8 pixels a clock at 480 MHz. Carrizo's
  8 pixels a clock is recalled, not measured.
- **ALU:** 23.6 M pixels x 64 instructions in 108 ms is 14 G shader
  instructions a second. If `vi_ps20.c` makes each vec4 `mad` four
  `v_mad_f32`, an assumption not checked in its output here, that is
  56 G lane operations a second: 30 % of 6 CUs x 64 lanes x 480 MHz.
- **Per draw:** the CPU spends 20 us submitting a one-quad draw, and 31 us
  with the 64-instruction shader, whose code and constants are copied
  into the arena with every draw. A 2,000-draw frame is then 40-60 ms of
  driver time before the GPU draws anything.

## What it means

**The GPU is not the bound.** Fill runs near half its peak and the ALU
near a third. That is lower than a tuned driver's, but within a few
times of it, not the sixty-fold gap to native 3DMark03 scores.

**The per-draw CPU cost is.** 20-31 us a draw is an order of magnitude
above what a native driver spends (recalled, not measured here). A
game test's hundreds to thousands of draws a frame turn it straight
into frame time. The PS 2.0 test's 2.5 fps (2026-12-20) is not
explained by this either: its few full-screen draws should run at
these rates. It needs its own look.

## Not covered

- No 3DMark03 run on the fixed build yet.
- Where inside the 20-31 us a draw goes (per-draw shader and constant
  copies, state packets, the PM4 build, the submission) is not split.
  The 11 us between SmallFill and SmallAlu points at the per-draw
  shader copy, which the plan's step 7 (resident programs) removes.
- The PS 2.0 test's own draws were not reproduced.
