# Gen3 render-target texture in the texture pool: drawn, cleared and sampled on the netbook

Date: 2026-12-22. Machine: the netbook (945GSE / GMA 950, 8 MiB stolen,
`W9QI2BE2`), Windows 98 SE, DirectX 9.0c, desktop 1024 x 576 at 16 bpp.
Driver set `45829815` (the code of `bc1fd2f5`), DRV, VxD, SETP, HAL, GL and
3DCIF by WININIT rename, all six hash-matched to the staged copies; boot
486. Plan:
[`../plans/gen3-render-targets-in-the-pool.md`](../plans/gen3-render-targets-in-the-pool.md),
phase 3. Evidence:
[`../probe/gen3-poolrt9-netbook-2026-12-22/`](../probe/gen3-poolrt9-netbook-2026-12-22/).

## Result

V9XD9 `/poolrt:4` **PASS**:

- 40 render-target textures of 256 x 256 were made as fillers, then the
  test texture. 33 of the 41 were placed in the pool (`TargetPoolPlaced`
  +33 per run, `TargetPoolRefused` 0).
- The core took the test texture as a target there: `TargetPoolBound` +1,
  and V9XD7.LOG reads `target-in-pool 01020000 00000400 00000100
  00000100`, which is aperture offset 16.1 MiB, pitch 1 KiB, 256 x 256.
- The blue clear went to the CPU path. `Dp2Clear2EngineColor` rose once,
  for the back buffer's clear.
- The red square was drawn by the engine into the pool target
  (`DrawTarget0: offset 01020000 draws 1`, `I9xxDrawsRefused` 0).
- Sampled onto the back buffer, the reads were (8, 16) `FFFF0000` red,
  (56, 16) `FF0000FF` blue and (8, 48) `FF0000FF` blue, all as expected.
- The netbook stayed up through every run, five of them on this boot.

So a Gen3 render target in pool pages is written by the render cache,
cleared by the CPU through the aperture and read back by the sampler
correctly. This is what pool Z showed for depth on 2026-12-07.

## What the first runs got wrong (the probe, not the driver)

- **Offscreen plain fillers.** The first fillers were
  `CreateOffscreenPlainSurface` X8R8G8B8 in `D3DPOOL_DEFAULT`. The runtime
  refused the first with `D3DERR_INVALIDCALL` (8876086C), so the test
  texture went to stolen memory (`TargetPoolPlaced` stayed 0). Why it was
  refused was not looked into. The fillers are now render-target textures
  themselves.
- **Stages 2 and 3 never reached the driver.** Neither the clear nor the
  draw arrived (`Dp2Clear2Calls` stayed 0, `TargetPoolBound` 0): nothing in
  those stages makes the runtime flush its command buffer before the
  device is released. They show setup and teardown only. Stage 4's
  back-buffer lock flushes.
- **The first stage 4 read the wrong row.** It read (8, 32) and (56, 32)
  and got blue at both. The red square covers texels 0-127 both ways, and
  y 32 samples texel row 130, so blue was the right answer at both points
  and the run said nothing about the draw. The counters already showed the
  draw had gone to the pool target. The reads moved to y 16, plus a
  bottom-left read that must stay blue, and the rerun passed.

## The default V9XD9 rows, with a control

The default V9XD9 run (no switch) on `45829815` reads `Result=FAIL`, with
PoolZ9 PASS and seven rows failing: TexAlpha9Decal (pixel `FF00FC00`) and
so TexAlpha9, Point9SpriteFf/Ps, and Clip9TlZFf/Ps/Off.

The netbook's previous set (`f0942494-dirty`, main 54f83b10 code, the
backup taken before this install) was put back by WININIT for one boot
(487), hash-matched, and the same V9XD9 run gave the same seven failures
with the same Decal pixel. So none of them come from this change.

Point9Sprite and Clip9TlZ already failed in the 1.4.0 release checks
(`../probe/1.4.0-release-checks-2026-12-08/gma950/V9XD9.TXT`), where Result
still read PASS. TexAlpha9Decal is newer than that record, and so is Result
reading FAIL. It is not traced here: no fixed-function texture stage is
touched by the render-target change, and the control shows the same.

## Not covered

- 3DMark 2001 SE at 1024 x 576 x 32 and 3DMark03 on the netbook (phase 3's
  rest), and Tom's GMA 900 at 1024 x 768 x 32 (phase 4).
- The offscreen-plain refusal.
- PoolRT9 joining the default V9XD9 run, which the plan allows now that
  the netbook has passed it.
- Why TexAlpha9Decal fails on the netbook.
