# GCN hardware vertices: AquaMark 3 was drawn wrong because the driver kept too few shaders

Date: 2026-12-26. Machine: HP t630 (W9QI1ED7, R7E Carrizo `1002:9874`),
Windows 98 SE, boots 89 to 94. AquaMark 3 Basic, its score test: 1024x768x32,
4x anisotropy, maximum details. Evidence:
[`../probe/t630-aquamark3-2026-12-26/`](../probe/t630-aquamark3-2026-12-26/).
It answers the
[issue of 2026-12-24](../issues/2026-12-24-t630-aquamark3-scenes-wrong.md).

## Cause

The driver kept 48 DirectX 9 vertex shaders a device. AquaMark 3 makes more
than 256. One that found no room was dropped without a word, and when the
program chose it the draw went on **as fixed function**. AquaMark's panels
are in pixel units, scaled by their shader; under an identity matrix each
panel of a few pixels covered the quarter of the screen up and right of the
centre. That is the white. The scenery drawn the same way made the rest.

The draw list of a wrong frame shows it: 171 fixed-function draws, corners
such as (62.00, 18.00, w 1.00), in a program that uses none.

## The steps, and what each showed

| Build | Picture |
|---|---|
| pixel shader table 32 to 256 entries | no better: 31 programs had been refused, a real fault, not this one |
| stage operations 12, 13, 16 and 18 made into pixel shaders | vehicles appear, the quarters stay |
| 48 to 256 vertex shaders, a draw under one not kept is dropped | white gone; no ground, no on-screen text |
| 2,048 vertex shaders in one pool | complete in all ten frames looked at, 90 s apart |

At 256 the counters had 3,124,121 draws dropped for want of their shader and
5,212,120 drawn. With the pool: 8,747,911 drawn (counters since boot), none
dropped, no shader without room, the pool filled to 79,869 of 524,288
dwords.

The dropped draws were not in the frame's draw list at first, so "no draw
lost" was read from it wrongly. They are now marked LOST there, and
`V9XD7.LOG` has a `vp-funcs` line: shaders not kept, kept, and the pool's end
and live dwords.

## What changed

- `d3d_vp.c`: shader tokens lie in one pool of 2 MiB for each DirectX 8 or 9
  device, found by handle; deleted ones' room is closed up when the end is
  reached. A draw under a shader not kept is no longer drawn as something
  else.
- `d3d_ps9.h`, `d3d_ps.h`: 256 pixel shaders.
- `d3d_ps.c`: BLENDTEXTUREALPHA, BLENDDIFFUSEALPHA, BLENDCURRENTALPHA and
  MODULATEALPHA_ADDCOLOR under a vertex shader with no pixel shader.
  ADDSIGNED, SUBTRACT, ADDSMOOTH and the others are still dropped, and
  logged (`dx9-lost`). The last three of the four are not claimed in the
  caps; AquaMark uses them all the same.
- `d3d_vi.c`, `d3d_core.c`: 64 translated vertex shaders, 64 pixel shaders
  and 32 parsed ones, from 4, 8 and 4, and 64 copies in the arena apart from
  the six tables. A frame uses about 14 vertex shaders. Each miss translated
  one again and dropped every copy.
- `vi_3d.c`: DB_SHADER_CONTROL's Z_ORDER is EARLY_Z_THEN_LATE_Z for draws
  with hardware vertices.

The first three are the core's, for every engine that takes hardware
vertices.

## Scores

| Build | Score | Average | Picture |
|---|---|---|---|
| 1.11.0, 2026-12-24 | 6037 | 6.04 fps | wrong |
| 256 vertex shaders | 7753 | 7.75 fps | no ground |
| this one | 6472 | 6.47 fps | complete |

The three draw different things and do not compare. What the larger caches
and the early depth test are worth by themselves was not measured.

## Checks

`run-checks.ps1` passes. The shader table's test failed for the 152 of 200
shaders past the 48th, and now holds 2,000 through 6,000 deletions and
remakes. V9XD9 on the t630 with this HAL: 158 of 158 rows, and 72 of 72 with
`/hwvs`. Not run on the R7 250, the R3E or the Cezanne, which share all of
it. No reference picture from another driver was compared.
