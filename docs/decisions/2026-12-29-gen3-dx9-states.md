# DirectX 9's blending, biases, sampler and volumes on the GMA 950

Date: 2026-12-29. Machine: the netbook W9QI2BE2, GMA 950 (945GSE, `8086:27AE`),
Windows 98 SE, DirectX 9.0c. Plan: slices 5f1, 5f2, 5f3 and 5f5 of
[`directx9c-shader-model-3.md`](../plans/directx9c-shader-model-3.md), taken
for Gen3 one row each, as
[`gen3-ps20-pixel-shaders.md`](../plans/gen3-ps20-pixel-shaders.md) left open.
Evidence: [`docs/probe/gen3-dx9-states-2026-12-29/`](../probe/gen3-dx9-states-2026-12-29/).

## What changed

Gen3 claims four more of the `V9X_D3D_DX9_*` groups at DDI 9: BLEND, BIAS,
SAMPLER and VOLUME.

- **Blending.** All five functions, the constant colour's two factors,
  SRCALPHASAT, the BOTH pairs and the write mask by channel (S5, S6 and
  `_3DSTATE_CONST_BLEND_COLOR`).
- **Depth bias.** S7 and `_3DSTATE_DEPTH_OFFSET_SCALE`, with S5's enable.
- **Sampler.** Mip LOD bias, border colour, mirror-once, U and V apart, and
  anisotropy. The part's most is 4 to 1, so `MaxAnisotropy` reads 4 (a new
  engine limit, 16 for every other engine).
- **Volumes**, for pixel shaders, up to 256 a side with mips. The 945 packs a
  level's slices side by side as they shrink; the 915 gives every slice its
  own chain.

The states are passes over the block the older builders make
(`i9xx_dx9.c`), so a draw that uses none of them sends the dwords it sent
before; a host test compares them. The stream checker holds each new dword to
the draw's declaration, as it does the rest. The 16-bit driver compiles none
of it.

## Card

V9XD9 on the first build:

| Row | 1.13.1 | First build |
|---|---|---|
| Blend9 | not claimed | PASS, 16 cases |
| Bias9 | not claimed | FAIL: `Short` on D16 and D24X8 |
| Sampler9 | not claimed | PASS, 12 cases |
| Volume9 | not claimed | PASS, slices and level 1 (L16 volumes not offered) |

### Killed: S7 counts the depth buffer's steps

The first build multiplied Direct3D's bias by 65536 for D16 and 2^24 for
D24X8, as the GCN map does. `Short` drew the biased surface through a gap it
should not cross.

`V9XD9 /biasunit`, new, finds by halving the bias that just crosses a known
gap, in millionths. On the first build (`biasunit-steps.txt`):

| Case | Expected | D16 | D24X8 |
|---|---|---|---|
| gap 10000 at depth 0.5 | 10000 | 2 | 2 |
| gap 40000 at depth 0.5 | 40000 | 2 | 2 |
| gap 10000 at depth 0.02 | 10000 | 2 | 2 |
| slope scale | 5000000 | 4990234 | 5000000 |

The slope's factor is Direct3D's own number. The constant was thousands of
times too large, which fits a value added to a depth of 0 to 1. Passed
unscaled (`biasunit-after.txt`):

| Case | Expected | D16 | D24X8 |
|---|---|---|---|
| gap 10000 at depth 0.5 | 10000 | 10000 | 10000 |
| gap 40000 at depth 0.5 | 40000 | 40002 | 40002 |
| gap 10000 at depth 0.02 | 10000 | 10011 | 10002 |
| slope scale | 5000000 | 4990234 | 5000000 |

The search stops 2 short, and a D16 step is 15. So the constant is linear,
the same for both formats and does not follow the depth's exponent.

### The final build

Blend9, Bias9, Sampler9 and Volume9 pass (boot 525, all nine installed files
matched by hash, built dirty from `a5afe4356`). Every V9XD32 verdict is
1.13.1's, and V9XGLP, V9XGLIDP, V9XR3DP, V9XWPRS and V9XFBCMP pass as they
did. `run-checks.ps1` passes.

## What it also changes

- DirectX 7 and 8 games' ZBIAS reaches the card: the core turns it into both
  biases. It was dropped on Gen3 until now. `D3DPRASTERCAPS_ZBIAS` is claimed
  for it, which the first commit missed.
- An older game's LOD bias and anisotropic filter are drawn if it sends them,
  but the DirectX 7 and 8 caps do not claim them on Gen3 as they do on
  Haswell.

## Games

Later the same day, windowed at 16 bpp on the same netbook. A throwaway HAL
counted the draws that carried a bias and dropped the bias in every other
8.192 seconds, so one still view shows both; `/biasunit` read 20000 (never
crossed) and 10000 by turns on it.

| Game | Biased draws | Picture |
|---|---|---|
| Half-Life, Direct3D, `crossfire` | 0 | about fifty bullet marks at range whole, on this HAL and on the one before it |
| UT2004 demo, `DM-Rankin` with six bots | 0 | nothing wrong seen in seven frames |
| Unreal Tournament, `DM-Fractal`, detail textures off | 0 | right |
| Unreal Tournament, `DM-Fractal`, detail textures on | 20,000 in eight frames' time, ZBIAS 15 | eight frames equal to the pixel |
| Unreal Tournament, `DM-Deck16][`, detail textures on | yes | walls, floor and ceiling the same in eight frames; only the turning pickups differ |

The first three were read without the cap claimed; Half-Life
was read again with it and still sends none. UT2004 was not.

- **Killed:** that Half-Life's bullet marks need the bias. It sends none.
- No game was found whose picture the bias improves. Unreal Tournament's
  detail pass draws the same triangles again, which LESSEQUAL passes without
  one. What this shows is that a game's bias of 15, slope included, pulls
  nothing through a nearer surface in those two views.

## Not covered

- 3DMark03 is the one DirectX 9 program run on it, on the merge with main
  (boot 530): Game Tests 2 and 3 lose their
  [white areas](../issues/2026-12-22-gen3-3dmark03-white-areas.md), and the
  netbook then
  [stopped answering in Game Test 3](../issues/2026-12-29-gen3-3dmark03-game-test-3-stop.md),
  cause unknown; a second run without downloads over its USB wifi got through
  Game Tests 1 to 3.
- V9XD9's `Ps20MathSincosTurns`, new from main, fails on that build: an angle
  of three turns. Not looked into.
- No DirectX 9 game has been run on it. `Sampler9`'s anisotropy case is not
  oblique, so it shows that the setting draws, not what it does to a floor.
- The GMA 900, 3100 and 3150 take the same code and none has run it. The 915's
  volume layout is host-tested only.
- A volume under fixed function or a 1.1 shader is not sampled as one.
- Two-sided stencil, point sprites and sizes over 2048 are still not claimed.
- Six V9XD9 cases fail as they did on 1.13.1: `TexAlpha9Decal`,
  `Point9SpriteFf`, `Point9SpritePs`, `Clip9TlZFf`, `Clip9TlZPs` and
  `Clip9TlZOff`. V9XD32's `T19` too.
