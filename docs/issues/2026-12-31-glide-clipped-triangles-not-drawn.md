# Glide's clipped triangles draw nothing, and Mortal Kombat 4 is black

Date: 2026-12-31. Status: **fixed; run on the RTX 3080 only.** The fault was in
the shared `GLIDE2X.DLL`, so it was on every card.

## Seen

The first run of Mortal Kombat 4 through our Glide, on the RTX 3080 (M-Y594FB,
boot 142). The game opened the board, swapped 3,780 frames and showed black. The
driver's own frame grabs were black too. The log's census: 775,358 calls of
`guDrawTriangleWithClip`, two triangles a frame drawn, which are the clear.

That call was a stub: counted, logged once and ignored. The game draws with
nothing else. It had not shown before because Glide offered no board on this card,
and the game then takes Direct3D
([the earlier fault](2026-12-28-rtx3080-first-games-faults.md)). Nobody is known
to have run it on another of our cards.

## Fix

`guDrawTriangleWithClip`, `guAADrawTriangleWithClip` and
`guDrawPolygonVertexListWithClip` draw as the plain calls do. 3dfx's cut the
triangle to the clip window in software first. Ours cuts every triangle to it
already (`glide_core.c`, `v9x_glide_queue_clipped`). The anti-aliased one is drawn
without the smoothing.

`V9XGLIDP` has six new checks: each of the three, from far off the screen, inside
the window and outside it. All pass on the RTX 3080.

Mortal Kombat 4 then drew its logo, menu, a demo fight and the high scores right
([pictures](../probe/rtx3080-opengl-glide-2026-12-31/mortal-kombat-4.jpg)).

## Left

- The new checks and the game on any other card.
- The other anti-aliased calls (`grAADrawTriangle`, the lines, points and
  polygons) are still stubs, and a game that uses them loses those parts of its
  picture ([list](../plans/w9xsmp-review-improvements.md)).
