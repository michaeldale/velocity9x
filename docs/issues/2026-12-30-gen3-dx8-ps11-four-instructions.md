# GMA 950, DirectX 8: ps.1.1 is claimed, and a shader with texreg2ar, texreg2gb or texm3x2tex draws nothing

Date: 2026-12-30. Measured on the GMA 950 netbook (W9QI2BE2), Windows 98 SE,
boot 547, driver 1.14.0 unreleased (`V9XHAL.DLL` CRC32 `ECDF87D4`), 640x480 at
16 and 32 bits, dispbench ccc3d22.

Status: open. Cause by reading at `515d0eeec`. No fix tried.

## Measured

Every ps.1.1 instruction was drawn through DirectX 8. Four cases leave the target as
it was: `texreg2ar`, `texreg2gb`, and `texm3x2pad` with `texm3x2tex` twice. Creating
the shader succeeds and so does the draw, so a program cannot tell. The other 86
cases that could be drawn are right.

Through DirectX 9 the same chip draws all four rightly, and 358 of 359 shader cases
in all.

## Cause

`d3d_core.c` drops a program marked `extended` unless the engine says `ps11_extended`,
which GA102 and Haswell's engines do; `PixelShaderVersion` stays 1.1 for the others.
So by reading every other card with DirectX 8 pixel shaders is the same. `ps11.h`:
"A refused shader is not drawn rather than drawn wrong."

Gen3's DirectX 9 path has translated all of ps.1.x since 2026-12-07
([decision](../decisions/2026-12-07-gen3-ps1x-on-the-2-0-path.md)).

No game is known to use them.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId w9qi2be2-gma950-v9x -Environment metal -EndpointHost <guest> -Tools DB3D8 -Db3d8Interface dx8 -Cases cases\C9.DBC
```

Fixed means no `draw-dropped`.

Evidence: dispbench `docs/results/w9qi2be2-gma950-v9x`, runs `20261230-173041` (16 bits) and `-173048` (32);
DirectX 9, `-173021` and `-173028`.
