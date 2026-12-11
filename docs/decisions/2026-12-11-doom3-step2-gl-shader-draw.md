# OpenGL cube maps and texture combine drawn on the HD 4600

Date: 2026-12-11. Slices 4b and 4c of item 4 in
[`docs/plans/opengl-doom3-arb-path.md`](../plans/opengl-doom3-arb-path.md)
(code in `2e8a5d56`; design in
[the shader-draw design](2026-12-11-doom3-step2-shader-draw-design.md)).

## What runs

- A cube object's copy is a DirectDraw 7 cube (`DDSCAPS2_CUBEMAP |
  ALLFACES`, 16-bit formats, video memory), each face filled through
  `IDirectDrawSurface7`. The HAL's log shows it placed as a Direct3D
  cube's chain is (`cube-create`, six `cube-surf` faces at 4x4,
  `cube-attach` for the other five faces).
- A batch whose enabled unit combines or samples a cube goes through
  render ABI 11's `draw_shader`: stages from `gl_combine.c`, the
  engine's wide vertex built from the batch and `batch_wide`, each
  target buffer in turn; a refusal before anything is drawn falls back
  to the ordinary draw, counted in V9XGL.LOG's `shader` line.

## The runs on the i5-4570

Each a whole intel-gma set by `run-release-checks.ps1`, desktop
1024x768x16, V9XGLP's new scene setting the state directly (4x4 cube,
+X (255, 128, 128), -Z blue; MODULATE by white at (1, 0, 0) and
(0, 0, -1); then COMBINE DOT3_RGBA of the +X texel and the colour
(1, 0.5, 0.5)).

| Run | Build | CubeLeft / Right | Dot3Left | What it showed |
| --- | --- | --- | --- | --- |
| 1 | `06b95862-dirty` | FFFFFF / FFFFFF | FF8284 | no shader batches: the primitives went to T&L capture |
| 2 | same, capture fixed | 000000 / 000000 | 000000 | 2 shader batches, 6 triangles, both draws failed ("other=2") |
| 3 | same, descriptor fixed | - | - | did not run: the agent refused connections after the restart |
| 4 | boot 481, same code | **FF8284 / 0000FF** | **FFFFFF** | `ShaderResult=PASS` |

Run 2's cause, from the code: the cube's descriptor broke
`v9x_r3d_validate_texture` (colour op 0, and a level count on a HW
texture, whose chain is its attachments). Run 3: Michael reported the
machine had "crashed back"; whether it crashed and what it showed was
not recorded here. Run 4 came after he brought it back.

In run 4 every other probe passes as before
([record](../probe/hd4600-gl-shader-draw-2026-12-11/run4/release-checks.md));
V9XSNA did not run, as on every run today. FF8284 is 255, 128, 128 at
565 and read back through 8 bits.

## Not done

- The extensions are not advertised: only V9XGLP sets this state.
- One texture size (4x4, one level), one format (565), unit 0 only; a
  cube on unit 1, two combined units, mipmapped cubes and 4444 cubes
  were not drawn.
- Unit 1's projective q is not yet a reason to take the shader draw
  (the batch still divides per vertex unless it combines or samples a
  cube).
- No other engine ran it.
