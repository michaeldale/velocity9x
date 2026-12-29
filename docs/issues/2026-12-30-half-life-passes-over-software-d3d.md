# Half-Life in Direct3D uses Microsoft's software renderer instead of ours

Date: 2026-12-30. Machine: i5-4570, `vbe` package at `347d8083b`, boot 698. Status: FIXED
2026-12-30: the game wants `D3DPTEXTURECAPS_PERSPECTIVE`, now claimed and drawn
([record](../decisions/2026-12-30-software-d3d-perspective.md)). 57 % of its time is in our
rasterizer since.
Record: [the first games](../decisions/2026-12-30-software-d3d-first-games.md).

Half-Life 1.1.1.0 with `-d3d` starts and plays, but V9XPROF puts its time in D3DIM.DLL
(31 % in a window, 47 % full screen, most of the rest in KERNEL32.DLL) and none in our
rasterizer. V9XDDP finds our device on this build (`D3DHalFound=1`), and Ballance and
3DMark 2000 draw on it.

## Suspects, untested

By reading `v9x_d3d_soft_describe_caps`, two things a game may insist on:

- `D3DPTEXTURECAPS_PERSPECTIVE` is not claimed: Direct3D draws are affine. The rasterizer
  has a perspective path, used by OpenGL and Glide.
- `D3DPTEXTURECAPS_SQUAREONLY` is claimed.

Half-Life's renderer file holds no readable text, so its checks were not read.

## Next

Claim perspective with the path behind it, and profile Half-Life again. Without it, large
near surfaces are also drawn bent, whatever Half-Life does.
