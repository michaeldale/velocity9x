# Minecraft 1.5.2 on an HD 2500 draws its title screen as blank boxes: BGRA, reversed packed types and the proxy texture refused

Date: 2026-12-04. Status: **title screen fixed on main `4bb1ec14`;
RESCALE_NORMAL and the holes behind tall grass (Gen6/7 Kill Pixel) fixed
on main `1d7a0752` and `719f6a03`; the colour blend factors (the console's
1280) fixed after them; 1.6.4's missing darkness (the texture matrix
never applied) fixed 2026-12-05; all measured on the reporter's
machine.**

GitHub issue 29 (Avon1, closed; comment of 2026-12-04) and report
V9X-QE89FR, driver 1.3.0 (`98d7ac50`), the HD 2500 `8086:0152` of
M-KCC008 (remote help), Windows 98 SE. The game is OptiFine's
1.5.2 build (`OptiFine_1.5.2_HD_U_D5`) from the Minecraft9xLauncher,
`C:\Minecraft9xLauncher\resources\versions\1.5.2`. Description: "minecraft 1.5.2 did not draw
properly". The same owner's Minecraft 1.0 was fixed the day before
([record](2026-12-03-minecraft-copytexsubimage-stub.md)).

## Seen

The reporter's screenshot shows the 1.5.2 title screen laid out with every button,
the logo and the text drawn as flat white or grey boxes, and the game's
console printing `1282: Invalid operation` "@ Post render" every frame.
The glview report lists GL version 1.1.0 and renderer "Velocity9x HD
4000" on this HD 2500 (the name is wrong; not looked into).

V9XGL.LOG's error summary for the Minecraft process:

| Error | Command | Count |
|---|---|---|
| 0500 INVALID_ENUM | glTexImage2D | 76 of 78 calls |
| 0500 INVALID_ENUM | glGetTexLevelParameteriv | 18 |
| 0500 INVALID_ENUM | glTexParameteri | 4 |
| 0500 INVALID_ENUM | glGetIntegerv | 2 |
| 0502 INVALID_OPERATION | glCopyTexSubImage2D | 1,552 |
| 0505 OUT_OF_MEMORY | glCopyTexSubImage2D | 40 |
| 0505 OUT_OF_MEMORY | glClear | 8 |

Every draw took the untextured path (6,424 batches, `hw=0/0`,
`hwtex creates=0`): no texture had an image. The 1,552 copy errors
follow from that: the copy's target texture has no level 0, so its
sub-image is INVALID_OPERATION, the 1282 in the console.

## Cause

`v9x_gl_tex_format_checks` took formats ALPHA, LUMINANCE,
LUMINANCE_ALPHA, RED/GREEN/BLUE, RGB and RGBA, types UNSIGNED_BYTE,
UNSIGNED_SHORT and EXT_packed_pixels' five, and target TEXTURE_2D only.
Everything else was INVALID_ENUM.

The log names the command, not its arguments, so which enums Minecraft
passed is inferred, not measured: Minecraft 1.5 (as best known here)
uploads in BGRA with UNSIGNED_INT_8_8_8_8_REV (GL 1.2) and finds its
largest texture by `glTexImage2D(PROXY_TEXTURE_2D, ...)` halving from
16384, reading the width back with `glGetTexLevelParameteri`. The proxy
target is GL 1.1 core, and both its calls were refused (the 18 query
errors). Minecraft 1.0 used RGBA bytes, which is why it drew.

## The fix

- Formats BGR and BGRA (GL 1.2, EXT_bgra) for glTexImage2D and
  glTexSubImage2D.
- GL 1.2's packed types: UNSIGNED_SHORT_5_6_5 and the seven `_REV` types
  (first component in the least significant bits), through the same
  table as EXT_packed_pixels' types, now with each type's element size.
- PROXY_TEXTURE_2D for glTexImage2D and glGetTexLevelParameter: the
  image is checked and only its size and base format kept, per level, in
  the context's texture state. One this ICD cannot make (edge past 512,
  a border) leaves the level all zero with no error; arguments no image
  could have (a non-power-of-two edge, a bad format) are still errors.
  glTexSubImage2D on the proxy stays INVALID_ENUM.
- The extension string is unchanged: GL_EXT_bgra is not offered, since
  glDrawPixels and glReadPixels do not take BGRA.

Host tests `test_bgra_and_reversed_uploads` and `test_proxy_texture`
(tests/host/test_gl_texture.c) failed before the change (the BGRA
upload stored nothing) and pass after it; the proxy test runs
Minecraft's halving loop and gets 512.

## Measured (M-KCC008, HD 2500, boot 60)

`run-release-checks.ps1 -Machine hd2500` installed main's intel-gma set
(built `6f878b38-dirty` before the commit, the same code as
`4bb1ec14`): 8 of 8 files hash-checked, V9XGLP, V9XGLIDP, V9XD32,
V9XFBCMP and V9XWPRS PASS, V9XR3DP COMPLETE.

Minecraft 1.5.2 run through the agent (`java.exe` with the launch
profile's arguments, `-TimeoutSeconds 100`, stdout captured):

- OptiFine's startup lines read `Maximum texture size: 512x512`: the
  proxy probe now answers.
- One `1280: Invalid enum` "@ Pre render" at startup, then no GL ERROR
  line; before, `1282` after every frame.
- V9XGL.LOG for the process: no glTexImage2D, glGetTexLevelParameteriv
  or glCopyTexSubImage2D error; one glTexParameteri and one
  glGetIntegerv INVALID_ENUM (below). Textured draws on the hardware
  path, e.g. one 10 s interval: 107 frames, 11 hardware textures,
  `hw=261921/1360432` batches/triangles against 948 untextured, nothing
  refused.
- An agent screenshot of a second run shows the title screen drawn:
  logo, splash text, buttons with their labels, the blurred panorama
  (not committed: the game's art).

## In a world: RESCALE_NORMAL refused (fixed), holes behind tall grass (open)

The reporter loaded a world on `4bb1ec14`'s set (report V9X-A9KGTY,
2026-12-04): the world draws, but the console prints `1280: Invalid
enum` "@ Post render" every frame and parts of the ground show the sky.
V9XGL.LOG for the process: glEnable INVALID_ENUM 24,018 times and
glDisable 23,367, around entity draws (`gl-error-before` lists
glRotatef, glColor4f, glPushMatrix, glTranslatef, glCallList). No draw
refused, none on the CPU.

The capability table held OpenGL 1.1's 60 enables; GL 1.2's
RESCALE_NORMAL (0x803A), which Minecraft 1.5 sets around each entity,
was INVALID_ENUM. The pname is inferred from the call pattern, not
logged. It is now a capability (TRANSFORM and ENABLE groups, queryable)
and draws as NORMALIZE: for unit normals under a uniform scale, the case
rescaling exists for, the two give the same normal. Host test
`test_rescale_normal` (tests/host/test_gl_light.c) failed before (the
enable set INVALID_ENUM, a normal halved by a scale of 2 lit 0.44) and
passes after (0.84).

Measured on M-KCC008 boot 61 (`5b2adeea-dirty`, the fix uncommitted, by
`run-release-checks.ps1 -Machine hd2500`): 8 of 8 files hash-checked,
the six probes PASS (V9XR3DP COMPLETE). The reporter's save
`world_1.5.2` loaded through the agent (list clicks need the button held
about 300 ms): over two minutes in the world, the process's only
gl-errors are the startup glTexParameteri and glGetIntegerv below; the
per-frame glEnable/glDisable errors are gone.

Still wrong in the same run: sky-coloured holes in the ground, in the
same place in two screenshots 30 s apart (not chunk loading), always
behind tall-grass and flower sprites. That pattern fits the sprites'
transparent texels writing depth without being discarded, so ground drawn
after them fails the depth test. `alpha-dropped` only applies to RGB565
textures, so the skip that drops an alpha test that can discard nothing
was not the suspect.

## Holes behind tall grass: Kill Pixel off under the alpha test (fixed)

The Gen7 path (`hsw_3d.c`, Ivy Bridge and Haswell) enables Direct3D's
and GL's alpha test in BLEND_STATE (DW1 16) but emitted 3DSTATE_WM with
Pixel Shader Kill Pixel (DW1 25) only for a pixel shader 1.x kernel that
discards, never for the fixed-function kernel. Ivy Bridge/Haswell Vol 2
requires that bit whenever the API alpha test is enabled, and Mesa's
gen7 WM state sets it for `Color.AlphaEnabled`. Without it the WM may
run the depth test and write ahead of the shader, so a pixel the alpha
test then discards has already written depth. Sandy Bridge's
`snb_3d.c` had the same gap (3DSTATE_WM DW5 22) and gets the same fix.

`struct v9x_hsw_draw` gains `alpha_test` (appended), filled from the
mapped blend state in `v9x_d3d_hsw_draw_desc`, OR-ed over a T&L batch's
segments (one WM serves them all), and zero for the depth fill. The
batch writers set Kill Pixel for it, with or without a pixel shader.
Host tests in `test_intel_hsw_3d.c` (`test_phase_f2b_depth_only`) and
`test_intel_snb_3d.c` (`test_draw_workload`, `test_ps11_workload`)
failed before (bit clear) and pass after.

Measured on M-KCC008 boot 62 (`5b2adeea-dirty`, both fixes uncommitted,
by `run-release-checks.ps1 -Machine hd2500`): 8 of 8 files, the six
probes PASS (V9XR3DP COMPLETE). `world_1.5.2` from the same spawn: the
ground behind tall grass and flowers draws, no sky showing through
(agent screenshot 50 s after Play, against the boot 61 ones). V9XGL.LOG:
only the two startup errors; `hw-refused=0`, `cpu=0/0`.

Not measured: the frame rate with Kill Pixel set (it can cost early
depth rejection on alpha-tested draws only), the Haswell 4570 and the
HD 3000 under the change, and Gen4/5 (`g4_3d.c`, a separate design).

## Colour blend factors refused: 1280 in the console (fixed)

Report V9X-XAWBKC (the reporter, on the boot 62 set, 2026-12-04 16:46):
"there are still some opengl errors in msdos prompt but game issues are
gone now". The console showed `1280: Invalid enum` at "Post render" in
the reporter's `test` world (creative, a bed, torches, a full hotbar).
V9XGL.LOG: `gl-errors 0500 in glBlendFunc count=175`; two of the
reporter's later runs that day 282 and 106.

Cause: `v9x_gl_prim_blend_func` held GL 1.1's tables (4.1.6), which
leave SRC_COLOR and ONE_MINUS_SRC_COLOR out of the source factors and
DST_COLOR and ONE_MINUS_DST_COLOR out of the destination ones. GL 1.4
(and NV_blend_square before it) takes them, and Minecraft 1.5.2 sets
them for the enchanted-item glint without asking for either; the ICD
reports 1.1. A refused call left the previous blend in place, so the
glint drew with whatever came before it.

Fix: the four are taken on either side and handed on as D3D's factors
(3, 4, 9, 10), which the interface already takes on both sides and
`d3d_hsw.c` maps on both. An engine that cannot draw one refuses the
draw, as it does for a Direct3D game asking the same. Neither the GL
version nor the extension string changes. Host test in
`test_gl_prim.c` (`test_errors_and_abi_state`'s tail) failed before (four
checks) and passes after.

Measured on M-KCC008 boot 64 (`d112aea3-dirty` ICD; boot 63's run went
out with the 20:03 package by mistake: `run-release-checks.ps1`
installs `build\win98se-intel-gma` as it stands and does not rebuild
it, so `build-all-packages.ps1 -Family intel-gma` must run first). The
six probes PASS on both boots. Minecraft 1.5.2, title, `world_1.5.2`,
back to the title, Quit Game: glBlendFunc errors 106 on boot 63's
(old) ICD, 0 on boot 64's. The reporter's `test` world at the
reporter's window size (about 525x336, dragged by the agent), title and
Quit Game: 0 glBlendFunc errors, where the reporter's run logged 175.
Only the two startup errors remain in each run. The glint itself was
not looked at in a screenshot.

## No darkness in 1.6.4: the texture matrix never applied (fixed)

The reporter's comment of 2026-12-04 15:34 on issue 29: "In Minecraft it
fails to show darkness", with two frames of a stone room in the
`win981_6_4` world, Minecraft **1.6.4** (the launcher's line reads
"Launched 1.6.4"), one with a torch and one without. Both drew the near
blocks fully lit; without the torch only the far centre went dark, which
is the game's fog. Frames: `owner-before-*.png` in
[`hd2500-texture-matrix-2026-12-05/minecraft-164`](../probe/hd2500-texture-matrix-2026-12-05/minecraft-164/).

Cause: the ICD kept `glMatrixMode(GL_TEXTURE)`'s matrix and answered
queries about it, but neither the CPU vertex path nor the T&L capture
ever applied it to texture coordinates. It also kept one stack for both
units, where ARB_multitexture gives each unit its own. Minecraft shades
blocks with a 16x16 lightmap on unit 1. Its coordinates run 0 to 240
(block and sky light times 16), and the game sets unit 1's texture
matrix to scale them by 1/256 and move them by 8. Unscaled, any light
of 1 or more clamps to the lightmap's last texel, the brightest, so
every block not at light 0 drew fully lit.

Fix:

- `gl_matrix.c`: one texture stack per unit (`V9X_GL_MATRIX_TEXTURE_UNITS`,
  2, checked equal to `V9X_GL_TEXTURE_UNITS` at compile time);
  MatrixMode(TEXTURE), push, pop and the queries address the active
  unit's. `gl_texture.c` sets that unit whenever the active unit changes,
  and `gl_attrib.c` when glPopAttrib restores it.
- `gl_prim.c`: at Begin, which units' matrices are not the identity;
  per vertex, after texgen, unit 0's coordinates through its matrix (all
  four, the emit divides by q) and unit 1's s and t as `(s, t, 0, 1)`,
  divided by their q. The current coordinates keep their values. A
  matrix on unit 0 keeps a primitive off the T&L capture, whose kernel
  takes s and t as given.
- Host tests: `test_texture_stack_per_unit` (`test_gl_matrix.c`) and
  `test_texture_matrix_in_pipeline` (`test_gl_prim.c`, Minecraft's
  lightmap matrix on unit 1). The pipeline test failed before (four
  checks: unit 0 and unit 1 coordinates untransformed, a unit 0 matrix
  captured by T&L) and passes after. build-host and run-checks passed.

Measured on M-KCC008, boot 67 (`57c105fb-dirty` intel-gma set, installed
by `run-release-checks.ps1 -Machine hd2500`, six of six probe runs exit
0; [record](../probe/hd2500-texture-matrix-2026-12-05/2026-12-05-1.4.0-release-checks.md)).
Minecraft 1.6.4 through the reporter's launcher, the reporter's world,
the same room: with the torch, the light falls off from the torch to the
far corners (`torch-lit.png`); with the torch broken the room is dark
(`torch-removed-dark.png`; levels x5 in `torch-removed-dark-x5.png` show
the same room, its colours banded at those levels). The torch was put
back and the world saved through Save and Quit. V9XGL.LOG for the run:
195,978,293 two-unit triangles, no draw refused, and only the startup
`glGetIntegerv` INVALID_ENUM (twice).

Not measured: Minecraft 1.5.2 (the same lightmap code) was not re-run;
no other game known to set a texture matrix was run.

## Not checked

- The glTexParameteri and glGetIntegerv INVALID_ENUMs (one each per
  run, at startup): their pnames are not in the log. OptiFine prints
  `OpenGL Mipmap levels: Not available (GL12.GL_TEXTURE_MAX_LEVEL)`, so
  TEXTURE_MAX_LEVEL is the likely glTexParameteri one; not changed.
- The OUT_OF_MEMORY (0505) in glCopyTexSubImage2D (54) and glClear
  (12), with draws failing NO_MEMORY (`result=6`), in the last seconds
  of the reporter's V9X-XAWBKC run: **reproduced, and not memory.**
  They come from closing Minecraft's window (its close box, or
  WM_CLOSE) instead of Quit Game. The game draws its title screen for a
  few more frames after the window is gone, and the ICD reports the
  window it can no longer bind (`v9x_gl_clear`'s
  `v9x_gl_bind_window` returning none, the copy's read, the draws'
  target) as OUT_OF_MEMORY. Boot 64, `d112aea3-dirty`: title screen,
  `close-window -Title Minecraft`: four draws `result=6`, glCopyTexSubImage2D
  0505 x37, glClear 0505 x9, the same eight commands before the first
  copy error as in the reporter's log. Three runs ended by Quit Game
  (two full size, one in the reporter's `test` world at 525x336) logged
  none. The snapshot in the same report has the run ending normally
  (`Watch1Ended=2`, 70 s after attach) with 937 MB of address space
  free at attach. Harmless (no frame left to draw into, last frames
  only); the error code is the ICD's choice, not changed.
- The renderer string reads "HD 4000" on this HD 2500.
