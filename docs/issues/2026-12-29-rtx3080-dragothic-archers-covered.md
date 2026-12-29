# RTX 3080: a scene of 3DMark 2001's Dragothic is covered by textures

Date: 2026-12-29. Machine: M-Y594FB (remote help), GeForce RTX 3080, Windows
98 SE, `nvidia` package. Status: open, not seen by us.

## Report

The owner, on build `cubes-2` (boot 65): in Dragothic's high detail test, the
scene right after the dragon's opening flight should show archers drawing their
arrows, and "the full screen is covered by a couple of textures" instead. The
rest of 3DMark 2001 SE looks right to them. An earlier note about missing models
was withdrawn by the owner.

To repeat: 3DMark 2001 SE, Selected Tests, only Dragothic, then Benchmark.

## Looked at, build `stencil-1`, boot 67

Relay screenshots take 4 to 8 seconds each, and about half come back one plain
grey, the test's clear colour. The scene itself was not caught:

- 11.2 and 11.3 s: the dragon over the roofs, right but for one plain dark
  four-sided area at the lower edge, over what may be the map's end.
- 17.2 s: soldiers in the square, with their shadows, right
  ([picture](../probe/ga102-stencil-2026-12-29/boot67-dragothic-high-17s.png)).

One frame's draw list, taken between those two times, has no draw that covers
the screen. It draws ten 128 by 128 shadow textures, so with the screen a frame
uses eleven targets, and the driver has eight tiled copies for them. Each one
beyond the eighth is copied out and in again every frame. That costs time;
whether it has to do with this fault is not known.

## Next

The owner is asked whether it still happens on `stencil-1`, for the time on the
counter, and for a photo.
