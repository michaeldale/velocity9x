# OpenGL cube map, combine and dot3 on the GMA 950: the shader scene passes, Quake 2 unchanged

Date: 2026-12-11. Machine: the netbook W9QI2BE2 (945GSE, GMA 950, Gen3),
boot 413, build `91a661f1` (clean, run-checks green). Evidence:
[probe folder](../probe/gma950-gl-extensions-2026-12-11/).

## Why

e7ee3dc4 offers `GL_ARB_texture_cube_map`, `GL_ARB_texture_env_combine` and
`GL_ARB_texture_env_dot3` on every engine that has the render ABI 11 shader
draw: Haswell, where Doom 3 used them
([record](2026-12-11-doom3-demo-in-game-hd4600.md)), and also Gen3
(`d3d_i9xx.c`), Carrizo (`d3d_vi.c`) and the GT218 (`d3d_nv50.c`), where
nothing had run. Every OpenGL program on those cards now sees a longer
extension string. Before 1.6 ships, each engine needs either a run or the
offer withdrawn.

## What ran

Release checks (`run-release-checks.ps1 -Machine gma950`): every probe
passes, no verdict changed from 1.5.0.

- V9XGLP: the extension string lists all three. The shader scene draws the
  same pixels as on the HD 4600: `CubeLeft=FF8284` (+X face, 255,128,128),
  `CubeRight=0000FF` (-Z face), `Dot3Left=FFFFFF`, `ShaderResult=PASS`, no GL
  error. `AlphaResult=SKIPPED-NO-ALPHA`: Gen3 publishes no destination-alpha
  format, as intended (no DX9 blend).
- V9XR3DP: `DescribeShaderStages=3`, DOT3 raw `0000FFFF` on 2 triangles,
  the unwritable op refused with the target kept.

Quake 2 demo (`+set vid_ref gl +map demo1`, 640x480x16 fullscreen): it
reads the new string, still chooses `GL_SGIS_multitexture`, and draws
demo1 correctly (screenshot). `timerefresh` 54.5 fps. V9XGL.LOG for the
run: no refused or invalid draws, no failed texture copies, two-unit
batches 2,742,457, shader batches 0 (Quake 2 never sets a combine mode),
no stub calls.

Serious Sam FE, the one game on the netbook that might use combine, stopped
at its CD check (the image is not mounted after a restart) and was not run.

## What it settles, and what it does not

Gen3 keeps the offer. The shader draw itself works on the GMA 950 for the
scene the probe draws, and a game that ignores the extensions is
unaffected.

Not run: a game that uses combine or dot3 on Gen3 (none on hand without
the Serious Sam image), and anything on Carrizo or the GT218. M-XP7053 has
been offline since 10 December, and no GT218 is left in the fleet. Those
two engines still offer the extensions unmeasured.
