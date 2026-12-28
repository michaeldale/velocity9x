# TeraScale pixel shaders, step 5: DirectX 8 shaders on an HD 5450

Date: 2026-12-28. Machine: W9QI0DAD, HD 5450 (Cedar, 1002:68F9), Windows 98
SE. Plan: [ati-terascale-ps11](../plans/ati-terascale-ps11.md). Files:
[w9qi0dad-cedar-ddi8-2026-12-28](../probe/w9qi0dad-cedar-ddi8-2026-12-28/).

Before: step 4's build, boot 169. After: `7234aa90-dirty`, this step's
changes, boots 170 and 171, 9 of 9 files hash-checked each time. Boot 171's
build adds counters only; the probes gave the same verdicts on both.

## Result

| Check | Before | After |
|---|---|---|
| `PixelShaderVersion` | FFFF0000 | FFFF0101 |
| V9XD32 T19, 32 and 16 bpp | SKIP-NO-PS | PASS, no wrong pixel |
| Every other V9XD32 verdict, also with `/ddi6` and `/ddi7` | PASS | the same |
| V9XDDP, desktop at 16 and 32 bpp | COMPLETE | `D3DDevice2HwDevCaps` gains 8000h; the rest differs only in addresses, handles and vblank timing |
| dispbench DB3D8 Draw, `/quick`, 16 bpp: probes passed, failed | 85, 6 | 280, 0 |
| the same, variants refused | 42 | 3 (32-bit indices, which the driver does not claim) |

T19 rows that ran and passed: Push, FourTex, Kill, Bem, PushFog, KillFog,
Normal, FfDot3, FfDot3F, FfBem, FfBem3, FfSpec, FfSpecFog, FfSpecU, FfSpec2,
FfTwo. Skipped because the driver does not offer the feature: Cube (step 6),
the DXT rows (step 7), FfBemL8 and FfBemL6 (X8L8V8U8 and L6V5U5, not
planned).

The six dispbench failures before were `NearCut` (four probes) and
`IndexRange.NegativeBase` (two). The plan guessed that DDI 8 would fix the
second; it did
([issue](../issues/2026-12-23-dx8-negative-base-vertex-draws-nothing.md)).

## 3DMark 2001 SE

1024x768, 32 bpp, 32-bit textures, software T&L.

- Boot 170, no grabs: ran to its score, 4085 (recorded, not compared). No
  draw refused, no triangle dropped, no engine timeout: every `M64Policy`
  count is what it was before the run.
- Boot 171, with frame grabs: ran to its score again, with the same zeros.
  `Ps11KernelsBuilt` went from 106 to 113, so seven of its shader programs
  were translated and drawn.
- Twelve grabbed frames looked at. Car chase, Dragothic and Lobby look right.
  So does the Advanced Pixel Shader test's water: ripples, reflections of the
  jetty and boat, the fish and rocks under the surface. There was no reference
  frame to compare with. The frames are 3DMark's art and are not committed.
- Nature was in no grabbed frame, and whether it ran was not established. It
  uses cube maps, which this chip does not offer until step 6; step 8 is its
  check.

## How it draws

`v9x_d3d_eg_draw_shader` takes the core's wide vertices as they are, with the
wide vertex shader (stride 112, six outputs) and step 2's translation of the
program. Up to four textures. Fog is applied inside the shader and alpha test
after it by the fixed hardware. Programs share step 4's 128 slots, keyed by
the program and its serial, which stages are projected or have no texture,
and fog.

- **Clipping.** This chip's guard band has not been measured, so nothing past
  the target's edge is sent: such triangles are cut to the target on the CPU.
- **Signed formats came forward from step 6.** The core publishes Q8W8V8U8,
  V8U8 and the bump operations wherever `draw_shader` exists. Without the
  formats the driver would claim what it then refuses. Only a pixel shader
  samples them; the fixed-function maps refuse them.
- **Constants and vertices are one arena request.** Step 4 asked for the
  constants after the vertices. Had that second request wrapped the arena,
  the batch's own vertices could have been overwritten before they were
  drawn. Found by reading; never seen on the card.
- A program that looks up a cube (texm3x3tex and its kin) in a bound texture
  is refused and counted until step 6.

## Which chips

`V9X_DD_ENGINE_CAP_D3D_DDI8` is in Cedar's claim only. HD 5570, 5770, 7470
and 7570 stay at DDI 7 until each passes this gate. They do share the draw
hook, and the core also gives it to OpenGL's shader draws, so those four
could now take translated programs through the OpenGL driver. None of them
has run it, and neither has OpenGL on this card. Trinity has neither.

**Corrected the same day, step 8:** this was wrong about the HD 7570. It uses
Cedar's own engine hook, so it has claimed DDI 8 since step 5's build. The
others claim it since step 8
([record](2026-12-28-terascale-ps11-step8-real-programs.md)).

## What it does not show

- Refused draws during the probes: V9XD32 2 and V9XDDP 2 for a texture
  operation, V9XDDP 1 for a texture format. Not compared with the build
  before, which was not asked. No verdict depends on them.
- Mip chains and filtering under a shader were not judged pixel by pixel.
- `M64Policy` counts refusals by reason; it does not say a picture is right.
- V9XDDP's report has a second file (V9XDD2.INI), which step 4's comparison
  did not fetch. It is kept here for the after side only.
- One card.

## Gates

`build-host.ps1` and `run-checks.ps1 -SkipHostTests` passed.
