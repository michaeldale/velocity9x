# OpenGL 1.1: points, lines, polygon modes and clip planes are not drawn

Date: 2026-12-30. Measured on the GMA 950 netbook (W9QI2BE2), Windows 98 SE,
boot 547, driver 1.14.0 unreleased (`V9XHAL.DLL` CRC32 `ECDF87D4`), 640x480 at
16 and 32 bits, dispbench 50077b7.

Status: open. Gaps the source knows of, gathered with what was measured; it had no
record. By reading at `515d0eeec` they are the front end's, so every card's.

| What | Measured | In the source |
|---|---|---|
| GL_POINTS, GL_LINES, GL_LINE_STRIP, GL_LINE_LOOP | nothing drawn, no error; 23 of 23 cases | `gl_prim.c`: "accepted, not drawn yet" |
| glPolygonMode LINE and POINT | drawn solid; 4 of 4 | `gl_prim.h` says so |
| glClipPlane | GL_INVALID_OPERATION, and nothing is clipped; 11 of 11 | the generated stub; no function takes slot 150 |
| glTexGen NORMAL_MAP and REFLECTION_MAP | GL_INVALID_ENUM; 4 of 4 | `gl_texgen.c` has 1.1's three modes. GL_ARB_texture_cube_map, which is advertised, adds these two |
| Clamping on one axis and wrapping on the other | the S axis decides for both; 2 of 2 | `gl_texture.c`: "one address mode for both axes" |
| Over 2,048 textures drawn from and alive | of 5,000, those from the 2,049th are wrong | `V9X_GL_HWTEX_MAX`; it does not evict for the count |

The first three are part of OpenGL 1.1, which the driver says it is. Which programs
miss any of them was not looked into.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId w9qi2be2-gma950-v9x -Environment metal -EndpointHost <guest> -Tools DBGL -Mode 640x480x16 -Cases cases\C6.DBC
```

C5.DBC has the clamping (`address:`), C4.DBC the many textures (5000 at once).

Evidence: dispbench `docs/results/w9qi2be2-gma950-v9x`, runs `20261230-181551` and `-174611` (geometry),
`-181350` (clamping), `-174031` (many textures).

## Over 2,048 textures: the soaks of the night to 2026-12-31

Same netbook, boot 552, driver 1.14.0 build e4467f5d8, 640x480, dispbench 76e0e29.

dispbench's `handles` soak keeps 3,000 small textures alive and draws each as a square.
In every frame 952 of them were missing, the background showing: 3,000 less 2,048. So
in 5, 10 and 20 minutes alike (53,312 squares in 56 frames in the first). With 1,286
alive all are drawn, before and after, so releasing textures gives the places back.
Nothing was refused and no error raised.

By reading at `cae594a14`: `v9x_gl_hw_texture` and its cube counterpart answer no once
`v9x_gl_hwtex_count` reaches `V9X_GL_HWTEX_MAX`, and count it as `V9X_GL_HWNO_TABLE_FULL`,
in the log's `hwno` line. The comment there says such a batch is drawn from the
CPU copy; on the GMA 950 it does not appear. A place is held by a texture once drawn
from until it is deleted, used lately or not. Direct3D's own table had the like at 256,
which darkened 3DMark 99 ([record](../decisions/2026-10-04-texture-handle-table-full.md)).
No OpenGL program is known to have so many.

Two ways: a larger table, or letting the texture longest unused go when it is full, as
is done when video memory runs out.

```
./scripts/run-bench.ps1 -ConfigId w9qi2be2-gma950-v9x -Environment metal -EndpointHost <guest> -Tools DBGL -Soak handles -SoakSeconds 120
```

Evidence: dispbench `docs/results/w9qi2be2-gma950-v9x/20261230-215748` and
`20261231-053723`, `DBGL.SOAK-handles.TXT`.
