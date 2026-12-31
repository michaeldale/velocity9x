# Execute buffers: the core folds fog in, and the engine may draw it again

Date: 2026-12-29. Found by reading, not measured on any card.

Status: OPEN for the hardware engines. The software engine is excepted since the same
day ([record](../decisions/2026-12-29-software-d3d-fog.md)).

## What the code does

`V9xD3dRenderPrimitive`, which serves DirectX 3 style execute buffers, mixes vertex fog
into each vertex's colour (`v9x_d3d_apply_vertex_color`). It then leaves `fog_enable`
and the factor in the specular alpha as they were, so an engine that fogs from that
alpha would do it a second time: half fog would come out as three quarters.

Folding is also wrong over a texture, since the fog colour is then multiplied by the
texel.

The specular colour is folded there too, and is left in place in the same way.

ViRGE needs the folding: it has no other fog (`d3d_virge.c`).

## What would settle it

A fogged triangle at factor 128 through an execute buffer, read back. V9XD32 and V9XDDP
fog through `DrawPrimitive` only, so neither shows it. If a card reads three quarters,
set `fog_per_pixel` in that engine's limits. Since 2026-12-30 that flag covers the
specular too, so the engine must also add that itself.
