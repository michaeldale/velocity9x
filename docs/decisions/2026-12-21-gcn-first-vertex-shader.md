# GCN on the t630: the first vertex shader run by the driver

Date: 2026-12-21. Machine: HP t630 (R7E Carrizo `1002:9874`), Windows 98
SE, DirectX 9.0c, boots 46-48. Steps 4 and 5 of
[the HW VP plan](../plans/ati-gcn-hardware-vertex-processing.md), wired
in: a vs_1_1 translated to GCN (`vi_vs.c`), drawn through the clip-space
viewport state (`vi_3d.c`) by the new engine op `draw_shader9_vs`.
Evidence: [`docs/probe/gcn-first-vertex-shader-2026-12-21/`](../probe/gcn-first-vertex-shader-2026-12-21/).

## Measurement build (6b0d00df, branch gcn-hwvs-measure, not merged)

The build is main 8293d9c3 plus a caps claim on the GCN engines:
- HWTRANSFORMANDLIGHT;
- vs_1_1, 96 constants;
- 16 streams.

`measurement-branch.diff` has it. It is not for main: fixed function
under hardware vertex processing has no GPU path yet (step 6), so every
other title would lose its fixed-function draws.

V9XD9 `/hwvs` made a hardware-vertex-processing device and drew under:
- a declaration of POSITION FLOAT3 and COLOR D3DCOLOR;
- vs_1_1 `m4x4 oPos, v0, c0; mov oD0, v1`;
- ps_2_0 `mov oC0, v0`, at 1024x768x16.

| Check | Pixels | Result |
|---|---|---|
| HwvsFull: identity, full-target quad | centre `FF00FC00` (green) | PASS |
| HwvsScale: x and y halved | centre green, an eighth in `FF0000F8` (blue) | PASS |
| HwvsCullCcw: CCW triangle, CULLMODE CCW | centroid blue | PASS |
| HwvsCullCw: the same, CULLMODE CW | centroid green | PASS |

`dx9-vs` counted 4 drawn and nothing declined: the engine's path drew
all four.

What the checks show:
- The runtime's records reach the driver as Phase 0 measured.
- The declaration maps to the shader's inputs.
- The translated program runs on the card. The scale check would fail
  if the matrix were not applied.
- The viewport transform, the W divide and the GPU's cull work, with
  the PA's facing clockwise front as D3D's.

## Main (8293d9c3), caps unchanged

- V9XD9 passed all 158 rows.
- `/hwvs` cannot make its device (`D3DERR_INVALIDCALL`, 8876086Ch).
- `dx9-vs` counted nothing.

The path is inert where the caps do not claim vertex shaders.

## Not covered

- Only four draws of one shader. Constants past c0-c3, relative
  addressing, multiple streams, indexed draws, depth and z clipping
  under a vertex shader were not run on the card, only in the host
  model.
- No title ran: 3DMark03 needs fixed function under hardware vertex
  processing (step 6) before the caps can be claimed on main.
- Vertex shaders under fixed-function pixels are counted and not drawn.
- The Cezanne (GFX9) has the op and did not run it.
