# A vertex shader's colours reached the pixel shader unclamped on GCN

Status: fixed on the R7 250 (GCN 1) for the colours and fog. The Carrizo
and Cezanne share the code and have not run the fix. Open on the GMA 950
and, by reading, on Haswell: a fog factor outside 0..1.

## What was seen

3DMark03 Game Test 4 on the R7 250, boot 609, with hardware vertex
processing: the mossy rock the butterfly lands on, in the last ten
seconds, was solid black in two runs. With the driver before that work
(boot 610) it was textured. Nothing was refused. The vertex work had been
pushed without its Game Test 4 frames being looked at.

## Cause

A measurement build (local branch `gcn-vsdraw-dump`) recorded every vertex
shader draw of the frames grabbed. The rock's program ends in
`dp3 oD0.xyz, c8, v1` with c8 = (-13.3, -29.1, -0.6): about -13 at its
first vertex. Its pixel shader is `t0 + t1 + v0`. Direct3D holds a vertex
shader's oD0 and oD1 to 0..1, so v0 should be 0 and the textures show;
`vi_vs.c` exported the -13, and the sum is black
([the draw](../probe/oland-vs-output-range-2026-12-24/gt4-rock-draw.txt)).

The generator is shared, so 1.11.0 has the fault on the Carrizo and
Cezanne. No report is known to be this.

## The rule, measured

New V9XD9 `/hwvs` rows write (3, -3, 0, 1) to oD0 and oD1 and 3 and -3 to
oFog. `SwvsRange` runs them on a software vertex processing device, where
Microsoft's runtime runs the program; `HwvsRange` runs them on ours.

| Row | Runtime's program | Ours, before | Both, fixed |
| --- | --- | --- | --- |
| oD0, oD1, ps_1_1 | held | not held | held |
| oFog 3 and -3 | not held | not held | held |

The ps_2_0 rows failed to create their shaders in the first run, so they
have a fixed result only. The runtime does not hold oFog, and Microsoft's
output register page says it is held before the rasterizer, so it is the
driver's to do, on the CPU's vertices too.

## Fix

- `vi_vs.c` holds oD0, oD1 and oFog to 0..1 before the exports.
- `d3d_ps9.c`, the CPU's vertex conversion every engine shares, holds the
  fog factor; `vi_vsfetch.c`, GCN's fetch of the CPU's vertices, the same.
- The reference interpreter holds all three. A host test with the rock's
  program failed before the generator was changed.

On boot 612 all twelve range rows pass, `/hwvs` 68 of 68 and the full run
158 of 158, and the rock has its texture at 0:57 and 1:04
([before](../probe/oland-vs-output-range-2026-12-24/gt4-rock-before-boot611.png),
[fixed](../probe/oland-vs-output-range-2026-12-24/gt4-rock-fixed-boot612.png)). `run-checks.ps1` passes.

## Open

- GMA 950 on 270b33f9: `SwvsRangeFogOver` and `FogUnder` fail
  ([run](../probe/oland-vs-output-range-2026-12-24/V9XD9-hwvs-gma950-270b33f9.TXT)). Its vertices are read in
  place, past the CPU's conversion, so this fix may not reach them.
- Haswell: its vertex fetch has no clamp either, by reading; the pixel
  shader would have to hold the factor. Not run.
- The Carrizo (offline) and Cezanne: the fix not run.
