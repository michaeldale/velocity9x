# Indexed draws an engine takes whole were not cut to a viewport smaller than the target

Date: 2026-12-22. Status: fixed in the code the same day, not measured on
any machine. Found by reading, while wiring the GMA 950's indexed draws.

## The gap

A viewport (or a DirectX 9 scissor) smaller than the render target is cut
in the core, for every engine alike, by `v9x_d3d_viewport_rect`
([record](2026-12-03-si-aps-water-red.md)). The list path, the two-unit
path and the shader paths ask it. `v9x_d3d_draw_indexed_whole`, which hands
an indexed call to an engine with a `draw_indexed`, did not, and no engine's
`draw_indexed` knows of a viewport.

So on an engine with that entry (Rage 128, the ATI engines in `d3d_vi.c`
that name it, Haswell) an indexed triangle that crosses a small viewport's
edge is drawn past it. Two things keep it rare: most programs clip to the
viewport themselves or let the runtime do it, and most viewports cover the
target. No report is tied to it, and nobody has looked for one.

## The fix

Before the engine is asked, `v9x_d3d_pool_cut` tests the call's vertices
against the rectangle, moved to pixel centres as the list path moves them.
One outside declines the call (`V9X_D3D_INDEXED_DECLINE_GUARD`), and the
list path draws it, which cuts. A viewport that covers the target costs one
test per call; a smaller one costs a read of each vertex.

## Owed

A picture that shows it: an indexed triangle across the edge of a
half-width viewport, before and after, on one engine with `draw_indexed`.
