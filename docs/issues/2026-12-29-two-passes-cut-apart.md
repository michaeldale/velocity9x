# White dots on a wall in Max Payne: a surface's two passes were cut apart

Date: 2026-12-29. Machine: M-Y594FB (remote help), GeForce RTX 3080, Windows
98 SE, `nvidia` package. **Status: fixed and seen right there the same day.
The fault is in code every card with pixel shaders shares; no other card has
run the fix.**

## Report

The owner, on build `pscull-1` (boot 68): "a texture glitch", whitish, in Max
Payne, everything else right. They left a quicksave at the spot.

To repeat: load the latest quicksave (F9). The room behind the doorway on the
left has a band of white dots along one triangle of its wall
([picture](../probe/ga102-dx9-2026-12-29/maxpayne-boot68-before.png)).

At 1920x1080 a relay screenshot goes on showing an old picture once the game
flips; the pictures here are the driver's own (`V9XTRACE -grab:1x1`).

## Cause

The game draws such a wall in passes at one depth, the second only where the
depth is less or equal: first the wall with fixed-function texture stages, then
its light map over it, which the driver draws with a pixel shader. The room
behind a doorway is drawn through a viewport the size of the doorway (the
frame's draw list has them, `VIEWPORT x 996 y 142 w 45 h 320`), and the core
cuts triangles to a viewport on the CPU. The first pass is cut by
`v9x_r3d_clip_triangle_rect`, the second by `v9x_r3d_clip_wide_rect`.

Both have the same formula, but Open Watcom keeps some steps in x87 registers,
with more bits than a float, and not the same steps in the two. Measured by
compiling `r3d_clip.c` with the driver's flags and cutting the same 200,000
random triangles both ways: of 335,686 corners 465 differ in x, 9,172 in y, 129
in depth and 13,325 in 1/w, always in the last bits. That is enough to move the
second pass a step of depth behind the first in some pixels. Those keep the
wall without its shadow, which is white.

The same holds for triangles cut at the near plane.

## Fix

One function finds where an edge is cut and one makes the corner's position,
for both kinds of vertex, with every step rounded to a float. The host test
`test_both_cut_alike` cuts 20,000 triangles both ways, at a viewport and at the
near plane, and compares bits. It fails on the old code and passes now.

On the card, build `ga102-s5-2`, boot 69, the same quicksave: no dots
([picture](../probe/ga102-dx9-2026-12-29/maxpayne-boot69-after.png)).

## Not checked

- Any other card. The corners' last bits change on all of them.
- Passes of which one is drawn by the CPU's path and one by the chip's own
  vertex units, on cards that have both. Those do not share this arithmetic.
