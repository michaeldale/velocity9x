# OpenGL triangles transformed on the CPU were not drawn (main only, never released)

Date: 2026-12-23
Status: **fixed.** Introduced by `be5bdc4a` (2026-12-23), after 1.10.0.
Every package's HAL had the code; seen on the HD 4600 and the GMA 950.

## Seen

V9XGLP, run on the i5-4570 as a control for
[the Haswell GT1 id](../decisions/2026-12-23-haswell-ult-gt1-0a0e.md),
reported `LitResult=differ` (40 of 48; all 8 two-sided samples black) and
every one of the T&L scene's 28,196 pixels different, where 1.10.0's release
check has `match` and 112. Its two frames showed which was wrong: the one
the chip transformed is right, the one the CPU transformed is empty.

On the GMA 950, whose chip does not transform vertices, the same scene drew
0 pixels.

The probe still said `Result=PASS` on both: neither key counts towards it.

## Cause

`be5bdc4a` added `flat` to `V9X_R3D_LIST`. The render interface's draw
(`v9x_r3d_draw_body`, which OpenGL and Glide use) fills the list field by
field on the stack and was not given the new one. A stray non-zero value asks
for a flattened copy of each triangle, a copy needs the staging buffer, this
path has none, and the list builder refuses the draw. What the stack held
decided whether a draw was lost, so other cards may or may not have shown it.
The Direct3D path sets the field.

The ICD copies the provoking vertex's colour itself (`gl_prim.c`), so the
field's value here is 0.

## Fix

`list.flat = 0ul` in `v9x_r3d_draw_body`.

Measured with the built HAL (SHA-256 `547a5d99...`), one restart each:

| | HD 4600, boot 588 | GMA 950, boot 508 |
|---|---|---|
| Lighting samples matched, before | 40 of 48 | 6 of 48 |
| Lighting samples matched, fixed | 48 of 48 | 48 of 48 |
| Scene pixels drawn (GMA 950, CPU), before and fixed | 28,196, 28,196 | 0, 28,200 |
| Pixels over 8 apart, before and fixed | 28,196, 112 | 0, 0 |

The fixed figures are the 1.10.0 check's on both. `run-checks.ps1` passes. No
other card, no game and no Glide program was run. Evidence:
`docs/probe/opengl-cpu-draws-2026-12-23/`.

## Left

V9XGLP's `Result` does not count `LitResult` or an empty T&L scene, so a
release check sees this only by comparing the keys with the last release.
