# TeraScale pixel shaders, step 6: cube maps on an HD 5450

Date: 2026-12-28. Machine: W9QI0DAD, HD 5450 (Cedar, 1002:68F9), Windows 98
SE. Plan: [ati-terascale-ps11](../plans/ati-terascale-ps11.md). Files:
[w9qi0dad-cedar-cubes-2026-12-28](../probe/w9qi0dad-cedar-cubes-2026-12-28/).

Before: step 5's build, boot 171. After: `97a9caba-dirty`, this step's
changes, boots 172 and 173, 9 of 9 files hash-checked each time. Boot 173's
build adds only the refusal described under "How it works"; the probes gave
the same verdicts on both, and its files are the ones kept. 3DMark ran on
boot 172's.

## Result

| Check | Before | After |
|---|---|---|
| V9XD32 T19 Cube, 32 and 16 bpp | skip-no-cube | pass, no bad pixel |
| T19 CubeMips (new), 32 and 16 bpp | not there | pass, no bad pixel on any of 4 levels of 6 faces |
| Every other V9XD32 verdict, also with `/ddi6` and `/ddi7` | PASS | the same |
| V9XDDP, desktop at 16 and 32 bpp | COMPLETE | differs only in addresses, handles and vblank timing |
| dispbench DB3D8 Draw, `/quick`, 16 bpp: probes passed, failed; variants refused | 280, 0; 3 | the same |

## 3DMark 2001 SE

1024x768, 32 bpp, 32-bit textures, software T&L, with frame grabs: ran to its
score, 3789 (recorded, not compared). No refusal, dropped triangle or engine
timeout was counted. `Ps11KernelsBuilt` went from 73 to 82.

**Nature ran.** One frame of it was grabbed: the lake with its reflections,
mountains, trees and rocks look right. There was no reference frame. The
Pixel Shader and Advanced Pixel Shader tests, Lobby, Dragothic and Car Chase
look right too. That Nature samples a cube on this driver was not traced.
Step 8 still owes Nature a proper look, and a game. The frames are 3DMark's
art and are not committed.

## The layout, measured

- The resource is DIM 3 (CUBEMAP), linear aligned, TEX_DEPTH 0, array slices
  0 to 5. These fields were recalled from Mesa and could not be checked
  against its source; the card draws right with them.
- Levels follow one another, each holding its six faces from +X in
  `D3DCUBEMAP_FACES` order. The address of level 1 is given to the sampler;
  it finds levels 2 and up by its own spacing.
- **A cube with levels has room for eight faces in each level, not six.**
  This was the open question: Linux's checker does not settle it, and GCN
  does pad to eight. The old Cube row could not tell, because it reads level
  0 only. CubeMips gives every texel a colour that names its face and level,
  and draws each level at exactly its own size. With six slots, level 2 of
  an 8x8 cube would start 800h bytes away from where the driver puts it.
  Only eight was run; six was not tried.
- A cube of one level is placed without the padding. Its six faces are read
  through one address, so nothing depends on it.

## How it works

The Direct3D 8 runtime passes a video-memory cube to CreateSurface whole.
`v9x_d3d_eg_create_cube` places it as one block and remembers where +X's top
is; a texture found there is a cube. A shader's stages that are cubes are part
of its key in the program cache. Faces are always clamped, whatever address
mode the program set, so a filter at a face's edge repeats that face's last
texel and does not blend with the next face.

A cube the driver did not place (its table of 64 is full, or the layout was
declined) is refused and counted. Without that its +X face would be sampled
as a flat texture. Found by reading; no test reaches it. The GCN engine
(`d3d_vi.c`) has no such check.

## Which chips

Cedar only. The HD 5570, 5770, 7470 and 7570 share the engine's limits
table, so its cube entry now says "with DDI 8" (`V9X_D3D_CUBES_WITH_DDI8`),
and those four stay without cubes until they claim DDI 8. None has run this.

**Corrected the same day, step 8:** this was wrong about the HD 7570. It uses
Cedar's own engine hook, so it has claimed DDI 8 since step 5's build. The
others claim it since step 8
([record](2026-12-28-terascale-ps11-step8-real-programs.md)).

## What it does not show

- Filtering across a cube's edges was not measured.
- Sizes above 8x8 and formats other than A8R8G8B8 were not judged on the
  card. The layout arithmetic is host-tested for 565 as well.
- The fixed-function map refuses cubes. On DDI 8 the core turns such stages
  into programs; no test here covers one.
- `texbem` into a cube stage is refused by the translator.
- One card.

## Gates

`build-host.ps1` and `run-checks.ps1 -SkipHostTests` passed. The new host
checks (layout, resource words, mapping, clamping, fixed-function refusal)
were written first and did not build without the code.
