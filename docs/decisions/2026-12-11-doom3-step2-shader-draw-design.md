# The render interface's shader draw: design for Doom 3's ARB path

Date: 2026-12-11. Step 2 of
[`docs/plans/opengl-doom3-arb-path.md`](../plans/opengl-doom3-arb-path.md).
A design, written before the code; nothing here is measured yet.

## What the ARB path draws

Read from id's GPL release (`neo/renderer/draw_arb.cpp`), not run: the
ARB backend is written for two-unit cards and uses two units. Each light
interaction is three passes:

1. Bump into destination alpha: unit 0 the normal map, unit 1 the
   normalisation cube map with three-component coordinates per vertex
   (the light vector, computed on the CPU), unit 1 `COMBINE` with
   `COMBINE_RGB = DOT3_RGBA`, sources `TEXTURE` and `PREVIOUS`, operands
   `SRC_COLOR`; colour mask alpha only.
2. Falloff times projection into alpha: unit 0 and unit 1 2D textures
   with object-linear texgen, unit 1's projective (S, T, Q); `MODULATE`;
   blend `DST_ALPHA, ZERO`, colour mask alpha only.
3. Diffuse (and specular) times destination alpha: a texture matrix on
   unit 0, blend `DST_ALPHA, ONE`.

Pass 2 draws on today's two-unit path apart from its projective unit 1,
which needs q per pixel. Pass 1 needs a cube map, a dot product and
unit 1's r. Those are what the shader draw is for.

## What the driver already has

- `v9x_d3d_ps_fixed` (`d3d_ps.c`): up to three Direct3D fixed-function
  stages written as a ps.1.1 program, host-tested against the reference
  interpreter, including DOTPRODUCT3 as a colour op.
- The core draws such a program through an engine's `draw_shader` for
  DDI 8 stages that bind a cube (UT2004 on the 4570): a table of the
  programs (`v9x_d3d_ps_fixed_table`), the texture factor and bump terms
  as constants (`v9x_d3d_ps_fixed_env`), textures described from their
  surfaces (`v9x_d3d_ps_texture`).
- The engine samples a stage as a cube when the surface was created as
  one: it knows a cube by where it placed it. So a cube reaches the
  engine only as a DirectDraw cube surface.

## Decisions

1. **A new interface entry, `draw_shader`, appended to
   `V9X_R3D_INTERFACE` (render ABI 11).** Describe gains
   `shader_stages`: up to 3 where the engine has `draw_shader`, 0
   elsewhere. A draw on an engine without it is UNSUPPORTED, counted;
   the ICD then draws the batch as today and counts the substitution,
   never silently.
2. **The draw states its stages in Direct3D's terms.** Per stage: a
   hardware texture (surface handle, 2D or cube), and the six raw
   `D3DTSS_COLOROP/ARG1/ARG2/ALPHAOP/ARG1/ARG2` values. The HAL hands
   them to `v9x_d3d_ps_fixed` unchanged. The program's table entry,
   constants and texture description reuse the DDI 8 path's.
3. **Vertices carry four coordinates per stage:** sx sy sz rhw, the
   diffuse and specular colours (D3DCOLOR, fog in specular's alpha as
   Direct3D has it), then s t r q for each stage. The HAL converts them
   to the engine's wide vertex (`V9X_R3D_SHADER_FLOATS`), where q is
   divided per pixel. This is where unit 1's r and q from step 1 land.
4. **GL to Direct3D is the ICD's, in a pure module** (`gl_combine.c`,
   host-tested): `REPLACE` is SELECTARG1, `MODULATE` with RGB_SCALE 1, 2
   or 4 is MODULATE, 2X or 4X, `ADD` is ADD, `DOT3_RGB` is DOTPRODUCT3;
   sources `TEXTURE`, `PREVIOUS`, `PRIMARY_COLOR` and `CONSTANT` are
   TEXTURE, CURRENT, DIFFUSE and TFACTOR; operand `SRC_COLOR` only at
   first (the program takes unmodified arguments). The GL 1.1 modes map
   as the two-unit path already does. Anything else (`INTERPOLATE`,
   `SUBTRACT`, `ADD_SIGNED`, complemented or alpha-replicated operands,
   a CONSTANT differing between units, since Direct3D has one factor) is
   not mapped: the batch draws as today, counted.
5. **`DOT3_RGBA` is a stage whose colour and alpha ops are both
   DOTPRODUCT3 on the same arguments.** `v9x_d3d_ps_fixed` refuses
   DOTPRODUCT3 as an alpha op today ("1.1's dp3 cannot write alpha
   alone"). It gains that one case, both ops alike, written as a single
   `dp3` to every channel. Whether Direct3D's own colour DOTPRODUCT3
   also writes alpha is recalled both ways in this tree's comments and
   is not settled here; this case only matches GL's definition.
6. **The ICD keeps cube textures as DirectDraw cube surfaces**
   (`IDirectDraw7`, `DDSCAPS2_CUBEMAP`), six faces copied from its own
   images as 2D textures already are, so the engine places and samples
   them as it does Direct3D's.
7. **When the ICD uses the shader draw:** a batch on which any enabled
   unit is `COMBINE`, or samples a cube, or needs a projective q on unit
   1. Every other batch takes the existing path unchanged.

## Order of work

1. `gl_combine.c`: GL unit state to `V9X_D3D_STATE_STAGE`, host tests.
2. `v9x_d3d_ps_fixed`: DOTPRODUCT3 as both ops, host test against the
   interpreter first.
3. ABI 11: the draw struct, validation, describe's `shader_stages`, the
   HAL entry over the DDI 8 machinery; a V9XR3DP check.
4. The ICD: cube surfaces, four coordinates per unit through the
   pipeline, submission and counters.
5. Step 4 of the plan: advertise `GL_ARB_texture_env_combine`, `_dot3`,
   `_add` and `GL_ARB_texture_cube_map` where `shader_stages` is non-zero,
   V9XGLP scenes on the 4570, then Doom 3.

## Not decided

- Whether three stages are worth offering before something uses them.
- Point and line batches under the shader draw (the DDI 8 path does not
  draw them either).
