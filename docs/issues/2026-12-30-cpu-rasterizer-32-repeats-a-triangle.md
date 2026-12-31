# CPU rasterizer: a triangle's texture stops after 32 repeats

Date: 2026-12-30. Machine: i5-4570, `vbe` package, boot 702. Status: open; seen in a probe,
in no game.
Record: [perspective](../decisions/2026-12-30-software-d3d-perspective.md).

A corner more than 32 repeats from the triangle's nearest one is pulled back to 32
(`V9X_D3D_SOFT_TEXCOORD_LIMIT`), which shrinks the texture's pattern across the triangle.
The rasterizer's fixed point holds no more (`V9X_D3D_RASTER_TEXCOORD_REPEATS`).

V9XDDP's raw pixels; 31 is blue, the right texel, and 2016 green:

| Row | HD 4600 | software |
|---|---|---|
| `WRatio10FarRaw`, `WRatio100FarRaw` | 31 | 31 |
| `WRatio1000FarRaw`, `WRatio10000FarRaw` | 31 | 2016 |
| `WHuge100Raw` | 31 | 2016 |

The first failing row spans about 65 repeats and a depth ratio of 1000: a floor running
from under the viewer to the horizon. The old flat drawing read 31 in three of these rows,
from a coordinate already pulled back to 16, not from drawing them right.

OpenGL and Glide draws on the CPU have the same limit.

## Next, if a game shows it

Carry coordinate times q, which stays small at the far corner, from the float, in place of
making both numbers fixed point first.
