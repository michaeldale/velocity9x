# RTX 3080: 3DMark03's fill-rate tests show glitches

Date: 2026-12-30. Machine: M-Y594FB (remote help), GeForce RTX 3080
`10DE:2216`, Windows 98 SE, `nvidia` package, build `ga102-mem-1`.
Status: **fixed, seen right on boot 95** (`ga102-snap-1`). The code it was in
serves DirectX 8 on every card that has it, and DirectX 9 on those with pixel
shaders 3.0; no other card has run the fix.

## As the owner reported it

3DMark03 completes at 1,800 points. Every test looks right to the owner but the
two fill-rate tests, single and multi texturing, which show graphical glitches.
What the glitches look like was not written down.

To see it: start 3DMark03, press Select, press Clear, tick both fill-rate
boxes, press OK and run the benchmark.

## What it was

The tests lay 64 full-screen rectangles over each other, all at the far plane.
Faint straight wedges showed in the sum, each one layer darker or lighter than
its neighbours, and their edges met at exact thirds of the screen
([frame](../probe/ga102-far-plane-2026-12-30/single-boot94-before.png),
[contrast raised, before above after](../probe/ga102-far-plane-2026-12-30/contrast-before-above-after.png)).

The corners' depths, read bit by bit from the driver's draw list of such a
frame, are 1.0 give or take a float step or so: what is left of a division by w. In
one frame 11 of 65 had a corner one step above 1. The core cuts triangles to
the depth range itself (`v9x_r3d_clip_depth`, since 2026-12-07),
and took the part past 1 away. A step above 1 is twice one below it, so between
a corner one step over and one a step under the cut falls at a third of the
edge. A calculation of all such pairs gives the points seen.

## What changed

A corner past the near or far plane by no more than 2^-20, eight steps above 1,
is put on the plane. One further out is cut as before. Both clippers do it, the plain
vertex's and the pixel shaders', so two passes over a surface still agree. The
host test (`test_depth_rounding`) failed before and passes now.

On boot 95 the wedges are gone from the
[single](../probe/ga102-far-plane-2026-12-30/single-boot95-after.png) and the
[multi-texturing](../probe/ga102-far-plane-2026-12-30/multi-boot95-after.png)
test, and V9XD9 and V9XD32 pass. The multi-texturing test was not captured
before the fix.

The bands along edges that the
[VMware card's record](../decisions/2026-12-16-vm-3dmark03.md) saw in these tests
and took for the scene's own may be the same. Not checked.
