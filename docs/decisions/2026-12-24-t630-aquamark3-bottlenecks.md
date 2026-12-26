# AquaMark 3 on the t630: where the frame goes, and a wrong picture

Date: 2026-12-24. Machine: HP t630 (W9QI1ED7, R7E Carrizo `1002:9874`),
Windows 98 SE, boot 81, HAL `d7914d7c` (1.11.0). AquaMark 3 Basic, its fixed
test: 1024x768x32, 4x anisotropy, maximum details. Evidence:
[`../probe/t630-aquamark3-2026-12-24/`](../probe/t630-aquamark3-2026-12-24/).

**The test scenes are drawn wrong**
([issue](../issues/2026-12-24-t630-aquamark3-scenes-wrong.md)), so the scores
are recorded and mean little. The shares below are of the work the driver
gave the GPU, right or not, and need repeating once the picture is right.

## Runs

| Run | Score | GFX | CPU | Average |
|---|---|---|---|---|
| plain | 6037 | 648 | 4266 | 6.04 fps |
| under V9XPROF, 4 frames grabbed | 5834 | 630 | 3827 | 5.83 fps |

## Where the main thread is

V9XPROF, 190 s of the second run, before any grab; the HAL rebuilt from
`d7914d7c` differs from the installed one in 15 bytes.

| Share | What |
|---|---|
| 49.9 % | waiting for the GPU: 27.1 % on a fence, 22.8 % for room in the ring |
| 5.5 % | waiting for a flip (`v9x_eg_scanout_live`, `v9x_eg_flip_pending`) |
| 27 % | the rest of the HAL: per-draw state, constants, arena copies; no function above 1.7 % |
| 11.5 % | AQUAMARK.EXE |
| 5.8 % | D3D9, KERNEL32, WINMM |

The GPU waits are long: 42.6 % of the time is in waits of 50 ms or more, 846
of them in 190 s. Many short waits would have meant the driver synchronises
too often. The GPU is behind, and is the first bottleneck.

AquaMark's own per-frame counters agree, from the plain run: of 154 ms a frame
it calls graphics, a fit gives 0.029 ms a draw (32 ms a frame) and 122 ms that
follows neither draws nor vertices. The fit is weak (R2 0.08).

With no GPU wait at all the CPU's half remains, so the most a GPU fix can give
here is about twice the frame rate.

## Why the GPU may be slow

By reading; none of these has been timed.

- **Depth is tested after the pixel shader, for every draw.**
  `v9x_vi_3d_common_state` writes `DB_SHADER_CONTROL` as 0 or the kill bit, so
  Z_ORDER is 0, LATE_Z: a hidden pixel is shaded in full. Only a shader that
  writes depth needs that. The code is the same on `2ebdace6`.
- No HTILE: hierarchical Z is forced off
  ([the depth record](2026-10-28-carrizo-depth.md)).
- Render targets and uncompressed textures are linear.
- The GPU was measured at 480 of 626 MHz on 2026-12-21, not read here.

## Killed

- Draws falling back to the CPU's vertices: the counters show every vertex
  shader and fixed-function draw on the GPU path, none refused.
- Too many small synchronisations: see the wait lengths.

## 2026-12-26

The picture is right since
[the shader tables' fix](2026-12-26-gcn-hwvp-shader-tables.md), and scores
6472. "None refused" under Killed is wrong: 0x104444 vertex shader draws
(1.07 million) had no pixel shader and were dropped.
