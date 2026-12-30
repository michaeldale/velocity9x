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
