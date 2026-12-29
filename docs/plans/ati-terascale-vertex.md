# TeraScale hardware vertex processing: vertices on the Evergreen Radeons

**Status 2026-12-29: done, all four steps, on the HD 5450
([record](../decisions/2026-12-29-terascale-vertex-shaders.md)): V9XD9's vertex
rows pass, 3DMark03 went from 553 to 1,675 and AquaMark 3 from 2,395 to
11,274. No game and no other card has run it.** Asked for by Michael after 3DMark03 and AquaMark 3 ran on the
HD 5450 with every vertex shaded by the processor
([the record](../decisions/2026-12-29-hd5450-3dmark03-aquamark3.md)).

## Why

[DirectX 9 on TeraScale](ati-terascale-dx9.md) put pixel shaders on the card
and left vertices with the processor. The core already has what a card needs
to take them, written for GCN
([that plan](ati-gcn-hardware-vertex-processing.md)): once an engine's table has
`draw_shader9_vs`, `d3d_core.c` claims hardware transform and lighting and
vertex shader 2.0, keeps the streams, declarations and constants, unrolls a
2.0's flow control, and makes a vertex shader of the fixed function. What is
missing is this engine's half.

## How

- A vertex shader becomes the same list of groups a pixel shader does, from
  the same generator (`ts_ps20.c`, contract in `ts_vs.h`), and the same
  encoder makes Evergreen words of it. It exports a clip-space position and
  the eleven parameters the pixel shaders already read.
- Streams are vertex buffers 0 to 15, fetched by D3DDECLTYPE in the shader.
  Constants are a constant buffer; those read through `a0` are vertex buffer
  16 over the same memory, whose end the card checks.
- The card clips, divides and applies the viewport. The processor's path has
  all three off.
- Points are four corners each, worked out in the shader, as GCN's are.

## Steps

1. **Translate**, on the host: every program of GCN's test, 3,000 random
   ones and the seventeen element types, run in the model against the vertex
   reference. Done.
2. **Draw**: the state, the vertex buffers, the indices, the program cache,
   and `draw_shader9_vs`, checked in the model from the batch's own words,
   then on the HD 5450 with V9XD9 against the processor's vertices. Done,
   but for the model running a batch's own words: the state is checked
   register by register instead (`test_eg_3d.c`).
3. **Fixed function**: DirectX 7 and 8's transform and lighting comes
   through the same call, so this is a check of the older tests and the
   claim, not new code. Done with step 2.
4. **Benchmarks**: 3DMark03 and AquaMark 3 again, and the record. Done.

## Not here

- Trinity (VLIW4) and the R6xx and R7xx: parked with the rest of their
  shader work. Their tables must not get the entry.
- Vertex shader 3.0, and drawing from the application's own buffers without
  a copy. The second is worth measuring once this draws.

## Risks

- The card's rules for clipping, provoking vertices and the last pixel of a
  line may differ from the processor's path. V9XD9 draws both.
- `a0` far below c0 reads what lies before the table and not zeros. Only a
  program outside Direct3D's rules does that.
