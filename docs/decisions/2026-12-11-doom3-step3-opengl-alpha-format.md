# OpenGL destination alpha on the HD 4600: format 4, and Doom 3 takes it

Date: 2026-12-11. Step 3 of
[`docs/plans/opengl-doom3-arb-path.md`](../plans/opengl-doom3-arb-path.md).

## Why

Doom 3 asks for 8 alpha, 24 depth and 8 stencil bits. On 2026-11-15 no
ICD format had alpha, so OPENGL32 gave it its generic format 5 and the
ICD was never loaded ([census](2026-11-15-doom3-demo-census-hd4600.md)).
Stencil has reached the ICD since render ABI 9 (format 3), and Haswell's
engine has kept an A8R8G8B8 target's alpha and drawn DST_ALPHA since
`0460c108`, for Direct3D only. The gap was the ICD and the render
interface.

## What changed: render ABI 10

- `r3d_abi.h`: version 10. Describe gains `alpha_targets`; the write
  mask gains `V9X_R3D_ABI_WRITE_ALPHA` (8); a clear's `color_value`
  carries alpha in its top byte. Describe 92 to 96 bytes. The HAL, ICD,
  Glide and 3DCIF move together, as for every ABI change.
- `d3d_core.c` describe: `alpha_targets` where a 32-bit target is
  published, the engine's limits keep alpha, and it claims DirectX 9's
  blending (`V9X_D3D_DX9_BLEND`), whose colour-write disables carry a
  masked alpha. That is Haswell and GCN; Gen3 claims no DX9 blending and
  is left out. GCN was not run.
- The interface's draw: `target_alpha` from the bound surface's own
  pixel format (as Direct3D's), and a masked alpha as
  `V9X_R3D_COLOR_WRITE_OFF_ALPHA`. Its clear: `alpha` likewise, and a new
  `write_alpha` in the CPU clear makes alpha its own channel; Direct3D's
  clear sets it, so its behaviour is unchanged. The engine fill is used
  for an alpha target only when alpha is written too.
- `r3d_validate.c`: the alpha bit and an alpha byte in the clear colour
  are now legal; bit 16 is not.
- ICD: format 4 is format 3 with `cAlphaBits 8`, offered where describe
  says `alpha_targets` and a stencil. Its back buffer is made A8R8G8B8
  (DDPF_ALPHAPIXELS); if DirectDraw refuses that, the drawable falls back
  to X8R8G8B8 with no alpha, logged. The context's `alpha_bits` keeps
  DST_ALPHA, ONE_MINUS_DST_ALPHA and SRC_ALPHA_SATURATE as they are
  (without it they still fold to ONE/ZERO), sets the write mask's alpha
  from glColorMask, puts the clear alpha in the clear, and answers
  ALPHA_BITS and glReadPixels' alpha.
- V9XGLP: an alpha scene (`AlphaResult`), skipped without alpha bits.

Host tests were written first and failed first: three in
`test_r3d_clear.c`, nine across `test_gl_state.c`, `test_gl_prim.c` and
`test_gl_get.c`, three in `test_gl_pixels.c`. `test_r3d_validate.c`'s
"bit 8 is invalid" check became bit 16.

## Measured on the i5-4570

Whole intel-gma set by `run-release-checks.ps1` (boot 473, build
`249b6a86-dirty`): every probe passes at the 16 bpp desktop
([record](2026-12-11-hd4600-abi10-release-probes.md)); V9XSNA did not run
(a dropped agent connection). There V9XGLP reports `AlphaBits=0`,
`AlphaResult=SKIPPED-NO-ALPHA`, as it should.

At 1024x768x32, `V9XGLP /format:4`
([INI](../probe/hd4600-abi10-alpha-2026-12-11/V9XGLP-format4-32bpp.INI)):
`Result=PASS`, 28 formats (four of ours), the chosen one 32 colour, 24
depth, 8 stencil bits, and:

| Key | Read | Expected |
| --- | --- | --- |
| AlphaClear | 40h | 64 (clear alpha 0.25) |
| AlphaOnlyLeft / Right | BFh / 40h | 191 written, 64 kept |
| AlphaOnlyRgb | 0000FFh | blue kept under an alpha-only mask |
| AlphaBlendLeft / Right | BFBFBFh / 404040h | white times DST_ALPHA |
| AlphaMaskedClearRgb / Clear | 404040h / FFh | colour kept, alpha cleared |
| StencilResult | PASS | on the same format |

The window's swap copies the A8R8G8B8 back buffer to the X8R8G8B8
primary; nothing refused it.

Doom 3 demo (`DOOM3Q.EXE`, windowed, `r_mode 3`, `r_shadows 0`): its
log says `...PIXELFORMAT 4 selected` and the ICD's log has
`DrvSetPixelFormat index=4 recorded=1` from its process. It then stops
where the plan expects, on `GL_ARB_texture_env_combine`,
`GL_ARB_texture_cube_map` and `GL_ARB_texture_env_dot3` not found
([log](../probe/hd4600-abi10-alpha-2026-12-11/doom3-qconsole.log),
[screen](../probe/hd4600-abi10-alpha-2026-12-11/doom3-stops-on-extensions.png)).
Desktop put back to 1024x768x16 afterwards.

## Not done

- No game that draws with destination alpha has run on format 4; the
  probe is the only drawing check.
- A front-buffer (GL_FRONT) draw on format 4 goes to an X8R8G8B8 copy
  without alpha; not exercised.
- GCN would offer format 4 by the same rule and was not run.
- Next in the plan: steps 1, 2 and 4 (combine, cube maps, dot3 through a
  shader draw), reconciling the unmerged `worktree-doom3-pixel-format`.
