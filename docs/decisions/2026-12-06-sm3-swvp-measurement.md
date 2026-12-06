# Shader Model 3.0 under software vertex processing: what the runtime sends

Date: 2026-12-06. Machine: the i5-4570 with the R7 250 (Oland), Windows 98
SE, DirectX 9.0c. Plan: the PS 3.0 step of
[`directx9c-shader-model-3.md`](../plans/directx9c-shader-model-3.md),
premises 3 and 4. Evidence: [`docs/probe/sm3-swvp-oland-2026-12-06/`](../probe/sm3-swvp-oland-2026-12-06/).

## Question

When a DirectX 9 application draws with a `vs_3_0`/`ps_3_0` pair on a
device with software vertex processing, what does the runtime hand the
driver? An FVF with eight coordinate sets, or a declaration? And how do
the vertex shader's outputs line up with the pixel shader's semantic
inputs? The answer decides the core's vertex path for PS 3.0, and
whether step 5 (hardware vertex shaders) is needed to get there.

## Method

- Measurement HALs, swapped onto the 4570 by WININIT and hash-checked,
  never committed. Each built from main (d8c902f8 and later) plus the
  new logging below, and claimed PS 3.0 in GETD3DCAPS9.
- The DX9 debug runtime (Summer 2004 `D3D9D.DLL`, `LoadDebugRuntime` 1)
  under V9XODS, so the runtime's reasons show.
- V9XD9 with a new `Sm3Outputs` row: the vs_3_0 and ps_3_0 of
  `tools/diag/sm3-effects/sm3_vs_outputs.fx`, as fxc tokens
  (`tools/diag/d3d9_probe_sm3.h`), drawn with DrawPrimitiveUP. The input
  declaration is POSITION FLOAT3. The vertex shader writes TEXCOORD0-7
  and COLOR0-1.
- The core now logs each vertex declaration's elements (`dx9-decl`,
  `dx9-decl-el` in V9XD7.LOG) and the opening tokens of the first 2.0-table
  programs (`ps9-create`, `ps9-code` in V9XPS.LOG).

The first plan was to run the effects in the Summer 2004 SDK's
EffectEdit. It does not start on Windows 98: it needs `MFC42U.DLL`
("A required .DLL file, MFC42U.DLL, was not found"). Every sample in
that SDK is a Unicode build, importing `RegisterClassW` and
`CreateWindowExW` (dumpbin). EmptyProject.exe opened no window and showed
no error. Windows 98 has no working wide-character versions of those
calls, so the samples cannot be the Win98 harness. The effects
themselves pass on the host
([`tools/diag/sm3-effects/README.md`](../../tools/diag/sm3-effects/README.md)).

## What claiming PS 3.0 takes

The runtime refused the HAL (GetDeviceCaps `D3DERR_NOTAVAILABLE`) until
the caps met PS 3.0's minimums. The debug runtime named one per run:

| Run | First complaint (`V9XODS-errors-runN.TXT`) |
|---|---|
| 1 | MaxTextureHeight and MaxTextureWidth should be at least 4096 |
| 2 | MaxTextureRepeat should be at least 8192 |
| 3 | MaxAnisotropy should be at least 16 |
| 4 | PrimitiveMiscCaps should have MASKZ, COLORWRITEENABLE, BLENDOP, FOGINFVF |
| 5 | none: the whole list below claimed at once, HAL accepted |

These follow Microsoft Learn's "Reporting Capabilities for Shader 3
Support". A PS 3.0 driver must report all of the following:

- 4K textures, 8K texture repeat, 16x anisotropy
- PS20Caps of all five flags, with depths 24 and 4, 32 temporaries and
  512 slots; 512 PS 3.0 slots
- PrimitiveMiscCaps: MASKZ, the three cull modes, COLORWRITEENABLE,
  CLIPPLANESCALEDPOINTS, CLIPTLVERTS, BLENDOP, FOGINFVF
- RasterCaps: MIPMAPLODBIAS, ANISOTROPY, COLORPERSPECTIVE, SCISSORTEST,
  DEPTHBIAS, SLOPESCALEDEPTHBIAS
- every compare function; every blend factor including BLENDFACTOR
  (SRCALPHASAT and the BOTH factors as sources only)
- TextureCaps: PROJECTED, CUBEMAP, VOLUMEMAP, MIPMAP, MIPVOLUMEMAP,
  MIPCUBEMAP, TEXREPEATNOTSCALEDBYSIZE, and no SQUAREONLY
- point and linear minification, mip and magnification filters, plus
  anisotropic minification for 2D textures
- WRAP, MIRROR, CLAMP, BORDER, INDEPENDENTUV, MIRRORONCE addressing
- every stencil operation including TWOSIDED
- FVF point size

Run 5 claimed them all whether drawn or not, which is only right for a
measurement. Which of them the runtime checks beyond the four named is
not known: claiming the whole list at once was enough.

A second check inside the same runs lagged one step behind the others.
In run 3 the two D3DCAPS9 checks named anisotropy while a third named
repeat; in run 4, PrimitiveMiscCaps against anisotropy. Its source was
not found. It stopped complaining in run 5.

Before claiming PS 3.0, then, the Oland needs real 16x anisotropic
filtering, 4K textures and 8K repeat, volume and mipmapped volume
textures, two-sided stencil, depth bias and slope-scaled bias, the blend
factor, border and mirror-once addressing, colour-write enable, BLENDOP
and point size. Each needs drawing, not just a cap bit. That is work
outside the shader core, and the plan did not list it.

## What the runtime sends

With PS 3.0 accepted (run 5), the `Sm3Outputs` row's shaders created
(`Sm3VsCreateHr`, `Sm3PsCreateHr` 0) and its draw returned 0. The other
rows (Draw, Scissor, Ps20, Ps14, Ps13, Depth, Contexts) passed under the
PS 3.0 claim.

**The vertex data is a declaration, not an FVF.** For the draw the
runtime created declaration 7, 11 elements
(`V9XD7-decls-run5.TXT`):

| Element | Offset | Type | Usage, index |
|---|---|---|---|
| 0 | 0 | FLOAT4 | POSITIONT 0 |
| 1-8 | 16-128 | FLOAT4 | TEXCOORD 0-7 |
| 9 | 144 | FLOAT4 | COLOR 0 |
| 10 | 160 | FLOAT4 | COLOR 1 |

So it is stream 0 with a 176-byte stride. Every vertex shader output is
a FLOAT4 under its semantic, the colours included: they are not
D3DCOLOR, so no FVF can describe them (`dx9-decl-no-fvf`). The core
therefore dropped the draw at its FVF layout (`dx8-fvf 0`) before any
pixel shader ran, and the row read the blue clear colour (`FF0000FF`).
No SETVERTEXSHADERFUNC arrived: the runtime ran the vertex shader
itself, as premise 3 said.

Fixed-function draws on the same device sent FVF-shaped declarations:
POSITIONT FLOAT4 + COLOR0 D3DCOLOR (FVF 44h), and POSITIONT + TEXCOORD0
FLOAT2 (FVF 104h).

**The pixel shader arrives as compiled, less its comments.** The ps_3_0
create (version FFFF0300, 548h bytes) begins straight with the defs:
the runtime removed fxc's CTAB comment block, and the core's parser
took the rest (status 0, `V9XPS-ps30-create-run5.TXT`). Its inputs are
therefore the dcls in our own fxc output: `dcl_texcoord0`-`7` in v0-v7,
`dcl_color0` and `1` in v8 and v9. (The 40-word log window ended
inside the defs; it is 96 words now.)

**Not settled by this run:** whether the declaration lists outputs in
output-register order or sorted by semantic. Here the two orders are the
same. A vertex shader that writes its outputs out of semantic order
would tell them apart. Either way the core should match by semantic.

## Conclusions

- Premise 3 holds on the 9x runtime. Software vertex processing runs
  vs_3_0 and sends transformed vertices. They come as a declaration of
  FLOAT4 elements by semantic, which PS 3.0 can consume with
  VertexShaderVersion 0. PS 3.0 therefore needs no hardware vertex stage
  for this path.
- The core's PS 3.0 vertex path must take declarations, not FVFs: map
  each element (usage, index) to the ps_3_0 input that declares the same
  semantic, accept FLOAT4 colours (unclamped), and widen the wide vertex
  for whatever a ps_3_0 can read. That is ten inputs plus position, more
  than the present 48-float layout's eight coordinate sets and two
  colours carry in kind, if not in count.
- Claiming PS 3.0 brings the whole caps list above, most of it outside
  shaders. That belongs in the plan before the PS 3.0 claim.
- Premise 4 (whether titles take an SM3 path with VS 0) is not touched
  by this: no title was run.

## The declaration path, built and checked

The core now draws a declaration no FVF describes. `v9x_dp2_decl_layout`
turns its elements into the core's vertex layout:
- POSITIONT FLOAT4 first
- COLOR0-1 as D3DCOLOR or FLOAT1-4
- any of TEXCOORD0-7 as FLOAT1-4, sets left out allowed
- FOG and PSIZE FLOAT1
- anything else refused, and logged as `dx9-decl-no-layout`

All four readers take colours through `v9x_dp2_fvf_color`:
- the 2.0 wide vertex: floats as given, unclamped
- the 1.1 wide vertex: clamped to [0, 1], 1.x's v# range
- the fixed-function vertex: packed to D3DCOLOR, saturated and rounded
  by fistp (a cast would need Watcom's `__CHP`, which the HAL cannot
  link)

A declared fog element feeds the 2.0 wide vertex's fog slot. Host
tests: `test_d3d_dp2_dx9.c` (the measured 11-element declaration, a
left-out set, fog, refusals, colour packing) and `test_d3d_ps9.c`.
Evidence: [`docs/probe/decl-path-oland-2026-12-06/`](../probe/decl-path-oland-2026-12-06/).

On the 4570, three things were measured:

- **The runtime refuses a fixed-function draw whose declaration no FVF
  describes.** A pre-transformed declaration with a FLOAT4 COLOR0 and
  TEXCOORD1 alone: DrawPrimitiveUP returned `D3DERR_INVALIDCALL`, and no
  record reached the driver. The debug runtime said only
  "DrawPrimitiveUP failed". So such declarations come only from the
  runtime's own vertex shader output.
- **A vs_2_0 takes the FVF route.** V9XD9's `Vs20Outputs` row (vs_2_0
  writing oD0 and oT1 only, with ps_2_0) drew `FFFF80FF` exactly, as
  worked. The runtime created no new declaration for that draw, only
  the fixed-function rows' two. So it handed over the results some
  other way, an FVF on the evidence, which the existing path drew. The
  FVF itself is not logged; that it was one is an inference.
- **The vs_3_0 draw now reaches the engine.** Under another measurement
  HAL claiming PS 3.0, the measured 11-element declaration was taken as
  a layout: no `dx9-decl-no-layout`, and no `dx8-fvf` drop where there
  used to be one. `Sm3Outputs`' two triangles reached the Oland's
  `draw_shader9`, which refused them (`ps9-refused-draw`) only because
  vi_ps20 does not take ps_3_0 yet. Every other row passed under that
  claim.

Not checked on the card: the pixels of a FLOAT4-colour vertex. They need
a ps_3_0 lowering, since only a vs_3_0 produces such a vertex and the
runtime pairs it with a ps_3_0. Also open: whether a ps_2_0 v# should
clamp a float colour. It never gets one by the evidence above.

## State left

The 4570 runs a HAL built from this tree with the measurement code
removed: logging and the declaration path kept, PS 2.0 claimed. V9XD9
there passes, `Vs20Outputs` included, with `Sm3Outputs` skipped
(`decl-path-oland-2026-12-06/V9XD9-2-vs20-ps20.TXT`). `LoadDebugRuntime`
is back to 0. The measurement HALs are not in the tree.
