# RTX 3080: a scene of 3DMark 2001's Dragothic is covered by textures

Date: 2026-12-29. Machine: M-Y594FB (remote help), GeForce RTX 3080, Windows
98 SE, `nvidia` package. **Status: fixed the same day; it was every card
with pixel shaders, not this one. Run on the RTX 3080 and the GMA 950; the
HD 4600 and the Radeons owed.**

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

## Cause, found the same day

The owner gave the time, just before 5 seconds, and a video. The driver's own
frame grab then caught the moment, 4.90 s
([picture](../probe/shader-path-culling-2026-12-29/rtx3080-archers-before.png),
[draws](../probe/shader-path-culling-2026-12-29/rtx3080-archers-before-draws.txt)).
Draw 147 is four triangles of stone wall right before the camera, which stands
inside that wall. Direct3D's back-face culling is what takes such a wall away.

**Draws that go through a pixel shader were never culled.** The core culls in
software, in the path of ordinary draws. Its paths for 1.x and for 2.0 and 3.0
shaders never asked for the mode, since the first of them was written on
2026-10-30. DirectX 8 draws without a shader take the 1.x path too where the
stages need a program, as this wall's did. Engines that read DirectX 9's
vertices in place (Haswell, GCN, Gen3) were not told the mode either. Only
draws whose vertices the chip transforms had it right.

No probe had a row for it: V9XD32's culling rows draw without a shader.

## Fix and measurements

The core drops a culled triangle before it builds its vertices, for all three
shader versions, and hands the mode to the engines that read in place.

New rows draw both windings under all three modes: `Cull` in V9XD32's T19, and
`Cull9` in V9XD9, smooth (in place where the engine can) and flat (by the core).

| Card | Row | Before | After |
|---|---|---|---|
| RTX 3080, boots 67 and 68 | `Cull` | the two back faces drawn | right |
| GMA 950, boots 542 and 545 | `Cull9` flat | the two back faces drawn | right |
| GMA 950, boots 542 and 545 | `Cull9` smooth | the two back faces drawn | right |
| GMA 950, boot 543 | `Cull` | not run | right |
| t630 (GCN), boots 121 and 122 | `Cull9` both, `Cull` | the back faces drawn | right |
| HD 4600, boots 718 and 719 | `Cull9` both, `Cull` | the back faces drawn | right |

Every other V9XD9 row on the GMA 950 reads as before, its known failures
included. The first try on that chip still drew the back faces in place: its
shader draws build their state apart from the ordinary ones, and that block did
not take the mode. So passing it on is no proof that a chip obeys it.

On the RTX 3080 the archers show, at the same 4.90 s
([picture](../probe/shader-path-culling-2026-12-29/rtx3080-archers-after.png)),
and 3DMark 2001 SE goes from 7,003 to 7,186.

## Owed

- Nothing on Haswell and GCN any more: both ran on 2026-12-30
  ([HD 4600](../probe/lock-rect-2026-12-30/hd4600/after-v9xd9.txt),
  [GCN](../decisions/2026-12-30-hd5450-far-cry-demo.md)).
- The other cards take the core's part, which is the same code everywhere:
  Evergreen, the GeForce 210 and VMware.
- The owner's look at Dragothic, Max Payne and Hitman 2. A game that relied on
  the missing cull would now lose a surface.
- Haswell removes clockwise triangles by calling the others the front, which
  would turn vFace and two-sided stencil round. Those draws go by the core
  instead, by reading the code; no program has tried it.
