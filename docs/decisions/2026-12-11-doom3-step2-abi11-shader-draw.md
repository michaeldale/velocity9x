# Render ABI 11: the shader draw in the HAL, drawn on the HD 4600

Date: 2026-12-11. Item 3 of the
[shader-draw design](2026-12-11-doom3-step2-shader-draw-design.md),
step 2 of [`docs/plans/opengl-doom3-arb-path.md`](../plans/opengl-doom3-arb-path.md).

## What was built

- `r3d_abi.h`, version 11: `V9X_R3D_ABI_SHADER_DRAW` (348 bytes) with up
  to three `V9X_R3D_ABI_SHADER_STAGE`s (72 bytes: a texture and the six
  raw Direct3D stage values), the texture factor, a specular flag, and
  vertices of 28 floats. Describe gains `shader_stages` (100 bytes);
  the interface table gains `draw_shader` (36 bytes). The ICD, Glide
  and 3DCIF move with the HAL.
- `r3d_validate.c`: `v9x_r3d_validate_shader_draw`: header, generation,
  target, vertex count, one to three stages, textures NONE or HW. CPU
  levels are UNSUPPORTED (the engine samples surfaces under a shader).
- `d3d_core.c`: `v9x_r3d_draw_shader_body`. Target, depth and state go
  through `v9x_r3d_describe` as an untextured draw; the stages through
  `v9x_d3d_ps_fixed`; the program into the table DDI 8's cube stages
  use (the slot lookup is now `v9x_d3d_ps_fixed_program`, shared); the
  factor through `v9x_d3d_ps_fixed_env`; each HW texture through
  `v9x_r3d_describe_texture`. The vertices are the engine's wide vertex
  as given (a compile-time assert holds 28 = `V9X_R3D_SHADER_FLOATS`),
  handed to `draw_shader` 96 triangles at a time. An unwritable program
  or a refusal before anything was submitted is UNSUPPORTED.
- Describe says 3 stages wherever the engine has `draw_shader` and a
  target format.
- V9XR3DP scene G: the shader draw untextured, DOTPRODUCT3 of factor
  (255, 128, 128) and colour (1, 0.5, 0.5) as both ops, so 1 in every
  channel; then BLENDDIFFUSEALPHA, which the program does not write.

Host tests first: `test_shader_draw` in `test_r3d_validate.c` failed 12
checks against a stub. Writing it exposed a slip of mine: the test had
first been put before the runner's failure reset, so its failures were
zeroed and the run said "passed". Fixed before the implementation.

## On the i5-4570

Whole intel-gma set by `run-release-checks.ps1`, boot 475, build
`1d956646-dirty` ([record](2026-12-11-hd4600-abi11-release-probes.md),
[V9XR3DP](../probe/hd4600-abi11-shader-draw-2026-12-11/hd4600/r3dp-V9XR3DP.INI)),
desktop 1024x768x16:

| Key | Value |
| --- | --- |
| DescribeShaderStages | 3 |
| ShaderDot3Result / Submitted | 0 (OK) / 2 |
| ShaderDot3Raw | 0000FFFFh (white at 565) |
| ShaderRefuseResult | 4 (UNSUPPORTED), target kept |

Every other probe passes as before (V9XD32 at DDI 5-7 and default,
V9XGLP, V9XGLIDP, V9XR3DP's earlier scenes, V9XFBCMP, V9XWPRS); V9XSNA
did not run (no report, as on the two earlier runs today).

## Not done

- No texture has been sampled through the shader draw: scene G has
  none. A cube texture needs the ICD's cube surfaces (item 4).
- Only the HD 4600 ran it. GCN, Gen3 and the other `draw_shader`
  engines describe 3 stages by the same rule, unmeasured.
- Nothing in the ICD submits it yet (item 4).
