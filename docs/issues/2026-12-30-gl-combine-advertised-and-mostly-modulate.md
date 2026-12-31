# GL_ARB_texture_env_combine is advertised, and most of it is drawn as MODULATE

Date: 2026-12-30. Measured on the GMA 950 netbook (W9QI2BE2), Windows 98 SE,
boot 547, driver 1.14.0 unreleased (`V9XHAL.DLL` CRC32 `ECDF87D4`), 640x480 at
32 bits, C2 at 16 as well, dispbench ccc3d22 and 50077b7.

Status: open. A gap the source knows of; the extension's name does not say it. By
reading at `515d0eeec` it is the front end's, so every card with a shader draw.

## Measured

With the extension offered, DBGL draws Direct3D's stage settings through it. These
come out as if the stage were MODULATE, or another plain mode:

- ADD_SIGNED, SUBTRACT and INTERPOLATE, whatever their arguments;
- any argument read as ONE_MINUS_SRC_COLOR, ONE_MINUS_SRC_ALPHA, or, for the colour,
  as SRC_ALPHA.

58 of the 301 state cases that could be drawn are wrong for it, and most of the 295
wrong combinations (of 451) and 104 wrong sequences (of 383) have one of these in them. REPLACE,
MODULATE (times 1, 2 and 4), ADD and DOT3 with plain arguments are right.

**An alpha-only texture's colour is white in the combiner,** 7 of 7 cases. OpenGL 1.3
(table 3.21) has it black: a combiner that REPLACEs with TEXTURE there gives (0, 0, 0).

## Cause

- `v9x_gl_combine_stage` (`src/opengl/gl_combine.c`) maps what its header lists and
  answers 0 for the rest; `v9x_gl_draw_shader_batch` counts it as `unmapped` and the
  ordinary path draws it, which knows only OpenGL 1.1's modes. No error is set.
- GL_ALPHA is stored as white with alpha (`gl_texture.c`), so that OpenGL 1.1's
  MODULATE gives the fragment's colour. The combiner reads the same texels.

Direct3D has a stage operation for each of these, and its fixed-function programs are
drawn on this chip: ADDSIGNED, SUBTRACT, LERP or BLEND*ALPHA, and the COMPLEMENT and
ALPHAREPLICATE bits of an argument.

A program that finds the extension uses it. Which games use the modes above was not
looked into. OpenGL 1.1's own BLEND, and DECAL of a texture with alpha, are wrong too: five of
the seven failures DBGL has recorded here since 2026-12-22.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId w9qi2be2-gma950-v9x -Environment metal -EndpointHost <guest> -Tools DBGL -Mode 640x480x16 -Cases cases\C2.DBC
```

Fixed means no wrong case but those with `cwrite=`. C5.DBC has the alpha textures (`fmt=A8`).

Evidence: dispbench `docs/results/w9qi2be2-gma950-v9x`, runs `20261230-173156`, `-173518`, `-174031`,
`-181447` and `-181611`; the own tests, `-181640`.

## More cards, 2026-12-31

dispbench 05e7114, 640x480 at 16 bits, runs of 2026-12-31 under its `docs/results`.

Of DBGL's own tests, OpenGL 1.1's BLEND (4 checks) fails on the t630, HD 4600, VMware and the
HD 5450 on the `vbe` package as on the GMA 950: the quad is not drawn, on any of the five. DECAL of a texture with alpha fails on the HD 4600 and that HD 5450, and passes on the
t630 and VMware. Two others fail on all five: the last levels of a 64x16 and of a 32x128
texture (`GL.Tex.NonSquareMips`) show the level before them.
