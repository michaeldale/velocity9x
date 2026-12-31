# OpenGL: a mipmapped cube map is drawn white

Date: 2026-12-30. Measured on the GMA 950 netbook (W9QI2BE2), Windows 98 SE,
boot 547, driver 1.14.0 unreleased (`V9XHAL.DLL` CRC32 `ECDF87D4`), 640x480 at
16 and 32 bits, dispbench 50077b7.

Status: open. Cause by the driver's log and by reading at `515d0eeec`. No fix tried.

## Measured

A cube map with a full chain of mip levels, sampled by a mipmap filter, comes out
white over the whole quad: 52 of 52 cases, six formats, sizes 64 and 256, every face
and level asked for. Cubes without mip levels are drawn. Through DirectX 7 and 9 mipmapped
cubes are drawn on this chip, but for
[two small faults](2026-12-30-gen3-cube-maps-two-small-faults.md).

## Cause

`C:\V9XDIAG\V9XGL.LOG` has, for each of them:

```
hwcube level 64x64 expected width 32
```

`v9x_gl_hwtex_upload_cube` (`src/opengl/gl_surface.c`) fills +X and then asks it for
the next level with `GetAttachedSurface(DDSCAPS_TEXTURE | DDSCAPS_MIPMAP)`. The other
five faces hang on the same surface and have both bits too, so what comes back is a
face, of the first level's size. The fill sees the wrong width and refuses, and the
object is marked `unusable`. The batch then goes the ordinary way, which knows no
cubes, and is drawn without a texture.

By reading, no card is spared: this is the front end's. Whether another DirectDraw
answers the levels before the faces was not tested.

## What might be done

Ask with `dwCaps2 = DDSCAPS2_MIPMAPSUBLEVEL` as well. No face has that bit, and
`d3d_core.c` tells the two apart by it already.

A sky or reflection cube with mipmaps would show this. No game is known to; whether
Doom 3's cubes have levels was not looked at.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId w9qi2be2-gma950-v9x -Environment metal -EndpointHost <guest> -Tools DBGL -Mode 640x480x16 -Cases cases\C5.DBC
```

Fixed means no `cube:` case with `levels=` is wrong.

Evidence: dispbench `docs/results/w9qi2be2-gma950-v9x`, runs `20261230-181350` (16 bits) and `-181447` (32).
