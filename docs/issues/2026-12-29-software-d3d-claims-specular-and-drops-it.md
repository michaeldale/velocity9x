# Software Direct3D claims specular highlights and does not draw them

Date: 2026-12-29. Measured on the i5-4570 with the `vbe` package, boot 694.

Status: FIXED 2026-12-30 with that one more colour; both probe checks read 1
([record](../decisions/2026-12-30-software-d3d-specular.md)).

V9XDDP reads `D3DSpecularGouraudOk=0` and `D3DSpecularTexOk=0`
([report](../probe/vbe-fog-2026-12-29/V9XDD.INI)). The software engine's report of
2026-09-26 has the first at 0 as well, so this is not from the fog or blend work.

The engine publishes D3DPSHADECAPS_SPECULARGOURAUDRGB. The core adds the specular colour
into the vertex colour for execute buffers only, and the engine never reads it. A draw
through `DrawPrimitive` therefore loses its highlights.

Direct3D adds the specular after the texture and before the fog. The rasterizer has no
such step, so a full fix is one more interpolated colour there. Adding it to the vertex
colour is right only for an untextured draw.
