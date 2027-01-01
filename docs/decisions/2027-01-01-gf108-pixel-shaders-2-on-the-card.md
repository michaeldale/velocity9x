# GeForce GT 630 (GF108): pixel shaders 2.0 on the card

Date: 2027-01-01. M-5F8HGW, DirectX 9.0c, boots 7 and 8. Slice 3 of
[the plan](../plans/nvidia-gf108-directx9.md); its gate is met. Evidence:
[`docs/probe/gf108-pixel-shaders-2-2027-01-01/`](../probe/gf108-pixel-shaders-2-2027-01-01/).

**DirectX 9 programs are told pixel shaders 2.0, and every V9XD9 row that is claimed passes:
241 rows.** The translator was right on the chip at first try. One setup value was missing.

## What this step offers

`V9X_D3D_GF108_DX9` is 1: pixel shaders 2.0 with 1.x, blends, depth bias, samplers, sizes,
stencil, volumes, points, sRGB, grey textures. Not vertices on the chip, clip planes, float
formats or queries; those are step 2, slice 4.

**Until slice 4 a DirectX 9 program is told of no vertex shaders on the card** (0.0; it was
1.1), so a game uses the processor for them, or declines the card. So slice 4 should follow
before anything is released.

## The fault of boot 7: four textures a stage

74 lines failed, sums among them: the rows whose 2.0 shader reads a texture. The rest passed.
The test's 2.0 texture shaders read sampler 15. The 1.3 and 1.4 rows, samplers 0 and 1, were
right.

`SET_BINDING_CONTROL_TEXTURE` (2200h + 16 a stage, `cl9097.h`) says how many textures and
samplers a stage has. The engine's start list, nouveau's, leaves it 22h: four and four.
Mesa's screen then sends 54h, 32 and 16 (`nvc0_screen.c`, `TEX_LIMITS`). We sent the first
and not the second. Sent now for the pixel stage; on boot 8 all of them pass.

It was there in Phase 5: a 1.4 shader may use six textures, and the fifth and sixth would
have been black since 2026-12-31. No test had more than four.

The host test did not see it because its stand-in for the chip had no such limit. It has the
start list's now, and fails 118 times without the fix. Anything Mesa's screen sets at its
start and we do not is a candidate for the next fault of this kind.

## Checked, boot 8

| Test | Result |
|---|---|
| V9XD9 | pass, 241 rows; depth written by a 2.0 and by a 1.4 shader (`DepthPs14`, new) among them |
| V9XD32 /bpp16, /bpp32 /z24 | 46 verdicts each, all as on boot 5 |
| V9XGLP, V9XGLIDP | pass |
| 3DMark 2001 SE, 1024x768x32, vsync on | 5697, from 5588; one run each |

No engine fault file. The RTX 3080's drawing module compiles to the same code.

**Open: point sprites fell.** 3DMark's figure is 0.5 MSprites/s, from 0.9 on boot 5 (0.8 in
a second run there). The table with DirectX 9 claims points that the DirectX 8 one does not
(`V9X_D3D_DX9_POINT`), so they may take another way now. Not looked into; to be measured
again in slice 4, when the chip's vertex programs make them.

## Not shown

The driver pushed has GitLab's main of the evening merged in and passes the gate; the card
ran the build before that merge. No game or benchmark of DirectX 9 has run on this card. Frames of 2.0 shaders were judged by
single pixels, not looked at.
