# Cezanne: Glide textures draw, and the t630's Direct3D changes hold

Date: 2026-12-23. M-VEYK4N (Ryzen 9 5900HX, `1002:1638`, GitHub issue 27),
the `ati` package of main `cfcc24a2`, boot 300, nine of nine files matching
the package by SHA-256.

Evidence:
[`../probe/cezanne-main-cfcc24a2-2026-12-23/`](../probe/cezanne-main-cfcc24a2-2026-12-23/):
`cezanne/` from `run-release-checks.ps1` for this one machine, `direct3d/`
from V9XD9 and dispbench's DB3D8 run after it on the same boot.

## Glide and OpenGL

The [black Glide textures](../issues/2026-12-21-cezanne-glide-textures-black.md)
are fixed.

| Check | Boot 271, `824ab1e6` | Boot 300, `cfcc24a2` |
|---|---|---|
| V9XR3DP `DescribeEngine` | 0 | 13 |
| Texture565 | 0000 | F800, as expected |
| TexturePalette | 0000 | 07E0, as expected |
| TexturePaletteChange | 0000 | 001F, as expected |
| ChromaKeyed | 0000 | F800, as expected |
| ChromaOff | 0000 | 07E0, as expected |

V9XGLIDP has no failure. V9XGLP passes with the renderer named "Velocity9x
Radeon Cezanne". Its textured draws should now go to the GPU instead of the
CPU, by reading; this run did not count them.

## Direct3D

| Test | Result |
|---|---|
| V9XD32, default, 16 bpp and `/ddi7` | pass, T25's flat shading included |
| V9XD9 | 158 of 158 rows |
| DB3D8 Draw, DirectX 9, hardware vertex processing, 16 and 32 bpp | 280 of 280 each |
| DB3D8 Cull, the same device, 32 bpp | 156 of 156 |
| DB3D8 Draw, DirectX 9 default device, 32 bpp | 280 of 280 |
| DB3D8 Draw, DirectX 8, 16 and 32 bpp | 280 of 280 each |

The hardware-vertex runs are the first on GFX9 of the flat-shading and
viewport-scissor enables found on the t630
([record](2026-12-23-flat-shading-takes-the-right-vertex.md)). There is no
"before" run of them on this machine.

V9XD9 and DB3D8 pass with the DirectX 9 path that reads vertices in place
in the build. How many draws took it was not counted: the counter is in a
measurement build only.

## Not measured

- A Glide or DirectX 9 game on this build. The owner has been asked how a
  Glide game looks.
- 3DMark.
