# Pixel shader 2.0 on the Oland: claimed, one requirement found, first draws right

Date: 2026-12-06. Machine: the 4570 (W9QI5A83) with the Oland R7 250
(1002:6610), Windows 98 SE, DirectX 9.0c. Plan:
`docs/plans/directx9c-shader-model-3.md`, step 4 (slices 4a-4c built
before this; this is the first card run, 4d's start). Evidence:
`docs/probe/ps20-oland-2026-12-06/`.

## What was claimed

Michael asked for the claim before PS 1.2-1.4 go through the new core,
so the card can be measured (the plan had put it last, 4e). The claim
is in GETD3DCAPS9 only, where the engine has `draw_shader9` (the Oland):

- PixelShaderVersion 2.0;
- D3DPSHADERCAPS2_0 at ps_2_0's limits (12 temporaries, 96 slots, no
  flow control, no extended caps) and 96 instructions executed;
- eight coordinate sets in FVFCaps.

D3DCAPS8 still says 1.1.

## Boot 354: the claim alone disables the HAL

V9XD9 on the claim alone: the caps came back zero and CreateDevice
failed with D3DERR_NOTAVAILABLE (8876086Ah). The debug runtime
(`d3d9d.dll`, Summer 2004 SDK; LoadDebugRuntime 1, captured with
V9XODS) said why, three times:

    Direct3D9: (ERROR) :HAL Disabled: Device that support at least shader
    2.0 has to support separate fog in FVF

The capability is the driver-only `D3DPMISCCAPS_FOGINFVF` (2000h,
Windows Kit `um\d3dhal.h` 2315, "Device supports separate fog value in
the FVF"). Microsoft Learn's "Clamping Fog Intensity Per Pixel" says a
shader 2.0 driver must set it, that the runtime then stops clamping fog
and sets `D3DPMISCCAPS_FOGANDSPECULARALPHA` itself, and that a vertex
may then carry a separate fog value (`D3DFVF_FOG`, also 2000h). Neither
the header nor that page says where in the vertex the fog value sits.

So PrimitiveMiscCaps gains FOGINFVF with the PS 2.0 claim, and
`v9x_dp2_fvf_layout` refuses an FVF with the 2000h bit: such a draw is
logged (`dx8-fvf`) instead of drawn with every later field misplaced.
Before this the bit was ignored. Pre-transformed vertices, as V9XD9's,
do not carry it; when the runtime sends one is not measured.

The same capture has "DDraw HAL does not support blt"; it was not
fatal before the claim and is not now.

## Boot 355: V9XD9 PASS

With FOGINFVF the HAL is offered: PixelShaderVersion FFFF0200,
CreateDevice OK. The new rows, every pixel exact against
`d9_matches`' tolerance:

| Row | Shader | Expected | Read |
|---|---|---|---|
| Ps20C31Green | `mov oC0, c31`, c31 green | FF00FF00 | FF00FF00 |
| Ps20C31Magenta | the same, c31 changed to magenta | FFFF00FF | FFFF00FF |
| Ps20S15Yellow | `texld` s15 through t0, times c31 (1, .5, 1, 1), yellow texture | FFFF8000 | FFFF8000 |
| Ps20S15Cyan | the same, cyan texture swapped in | FF0080FF | FF0080FF |

V9XPS.LOG's `ps9-summary` for the device: 0 draws dropped, 8 triangles
drawn through `draw_shader9` (four quads). So the draws went through
the new path, not a fallback, and c31 and s15 changed between draws
reached the card. The draw and scissor rows still pass.

V9XD32 on the same HAL: PASS (T12-T16, T19, T21; T18 no T&L device and
T24 no D24S8, as before). 3DMark 2001 SE (DirectX 8, PS 1.1 path), all
21 tests at 1024x768x32, compressed textures: completed, 5544.

The HAL run was built from the working tree just before the commit that
records this (installed by WININIT, hash checked).

## Shader depth (later the same day)

`vi_ps20` exports oDepth to MRTZ, channel 0, before the colour export.
The draw now sets, when the program writes depth, `DB_SHADER_CONTROL`
Z_EXPORT_ENABLE (bit 0, Z_ORDER left LATE_Z) and `SPI_SHADER_Z_FORMAT`
32_R (1), both from Mesa's `sid.h`; the Oland had refused such programs
until then. V9XD9 gained depth rows, each on a D16 depth surface cleared
to 1.0, test LESS, worked by hand (the program's comment has the
arithmetic):

| Row | Expected | Real HAL | Z export forced off |
|---|---|---|---|
| VertexControl (no oDepth: red at z 0.2, green at 0.9) | red | red | red |
| Reverse (red z 0.2 oDepth 0.8, then green z 0.9 oDepth 0.3) | green | green | **red** |
| NoWrite (red oDepth 0.8 writes off, green oDepth 0.9) | green | green | green |
| AlternateBehind (green oDepth 0.3, then no-oDepth magenta z 0.4) | green | green | **magenta** |
| AlternateFront (then magenta z 0.2) | magenta | magenta | magenta |

The control is the same HAL with `ps_z_export` forced to 0. With it the
card tests the interpolated depth, so the rows tell the two apart, and
the new state is what makes the card take the shader's. Real HAL:
V9XD9 PASS, `ps9-summary` 26 triangles drawn, 0 dropped.

One run disagrees and is not explained. The first control run had no
VertexControl row, and its first depth draw was the depth shader's.
Every row then read as shader depth, with the Z export state off. With
VertexControl drawn first, the second control run read vertex depth
as the registers say. Both reports are in the probe folder
(`-zexport-off-first`, `-zexport-off`). Not rerun: the discriminating
pair above is what the conclusion rests on.

## Two devices at once

The plan's context-isolation gate. V9XD9 opens a second windowed HAL
device. Device A runs the c31 shader; B runs the s15 shader times c31
with a yellow texture. The draws alternate, each device changing only
its own state:

| Row | Expected | Read |
|---|---|---|
| A, c31 green | FF00FF00 | FF00FF00 |
| B, c31 (1, .5, 1, 1), yellow | FFFF8000 | FFFF8000 |
| A again, nothing set | FF00FF00 | FF00FF00 |
| A's c31 set magenta; B drawn | FFFF8000 | FFFF8000 |
| A | FFFF00FF | FFFF00FF |
| B's texture swapped to cyan; B | FF0080FF | FF0080FF |
| A | FFFF00FF | FFFF00FF |

V9XPS.LOG has one `ps9-summary` per context: B 6 triangles, A 8 more
than its 26 from the rows before, none dropped
(`V9XPS-ps9-summary-contexts.TXT`). If the PS 2.0 state were shared,
the third row would have read A's shader through B's c31 (FFFF80FF).
That is reasoned from the row order; a shared-state HAL was not run.

## Pixel shader 1.4 through the same path

Step 4e. A DDI 9 `ps_1_4` create now goes to the 2.0 table, and
vi_ps20.c lowers it by the 1.x rules (ddi9-on-win9x.md section 6).
Caps answer PixelShader1xMaxValue 8 with PS 2.0. HAL built from
e01fb3c1 plus the uncommitted 1.4 change, installed by WININIT rename,
hash matched; R7 250 (Oland) in the 4570.

V9XD9's new `Ps14` row: `texld r1, t0; mul_x2 r0, r1, c1`, c1 = (1,
0.25, 1, 0.5), texture on stage 1 only (stage 0 empty):

| Row | Expected | Read |
|---|---|---|
| stage 1 yellow | FFFF8000 | FFFF8000 |
| stage 1 cyan, swapped | FF0080FF | FF0080FF |

The result reads orange only if stage 1 was sampled (stage 0 would read
black), the _x2 shift applied (green 0.25 to 0.5), and the
application's c1 was used. Draw, Scissor, Ps20, Depth and Contexts
pass in the same run. Its four `ps9-summary` lines show none dropped
(`docs/probe/ps14-oland-2026-12-06/`).

The card run doesn't cover bem, phase, texcrd, texdepth, _dz/_dw, cube
stages, co-issued pairs, or a result past the target's range. Those are
held to the interpreter in tests\host\test_vi_ps20.c only. No game or
benchmark using 1.4 has been run.

## Pixel shader 1.2 and 1.3 through the same path

Step 4e, second half. DDI 9 `ps_1_2` and `ps_1_3` creates go to the 2.0
table. vi_ps20.c runs 1.1-1.3 with texture registers t0-t3 in the
temporaries' spare slots, apart from the interpolated sets. HAL built
from 7a7bae4b plus the uncommitted 1.3 change, installed by WININIT
rename with a matching hash; same card.

V9XD9's new `Ps13` row: `tex t0; texreg2ar t1, t0; mul r0, t0, t1;
mul_x2 r0, r0, c1`, c1 = (1, 0.25, 1, 0.5), stage 1 cyan throughout:

| Row | Expected | Read |
|---|---|---|
| stage 0 yellow | FF008000 | FF008000 |
| stage 0 cyan, swapped | FF0080FF | FF0080FF |

The colour depends on both lookups: t0 alone, or a texreg2ar lookup of
the wrong stage, gives a different value. Everything else in V9XD9
passes in the same run. The main device's `ps9-summary` reads 42
triangles against 38 in the 1.4 run, the four extra being the two Ps13
quads; none dropped (`docs/probe/ps13-oland-2026-12-06/`). The old 1.1
table refuses 1.3, so these draws can only have gone through the new
path.

The card run doesn't cover texbem(l), texm3x2 and texm3x3 (including
depth and the reflections), texdp3(tex), texcoord, texkill, projected
stages or co-issue at 1.1-1.3. Those are held to the interpreter in
tests\host\test_vi_ps20.c only. No game or benchmark using 1.2 or 1.3
has been run.

## Not covered

- oDepth under multisampling or with a D24 surface: only D16 was run.
- `D3DFVF_FOG` vertices: refused; where the fog value sits is open.
- Games and 3DMark03: none run under PS 2.0 yet.
