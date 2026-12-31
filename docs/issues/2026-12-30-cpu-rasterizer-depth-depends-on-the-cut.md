# CPU rasterizer: a flat surface's depth depends on how it is cut into triangles

Date: 2026-12-30. Found in a host program at `347d8083b`; seen in no game. Status: open.
Record: [the first games](../decisions/2026-12-30-software-d3d-first-games.md).
Program and output: [zsplit.c](../probe/vbe-first-games-2026-12-30/zsplit.c),
[zsplit.txt](../probe/vbe-first-games-2026-12-30/zsplit.txt).

A flat four-cornered surface is drawn with depth writes, then again at the same depth under
LESSEQUAL:

| Second pass | Pixels it missed, over four slopes |
|---|---|
| the same triangles, or their corners in another order | 0 % |
| cut along the other diagonal | 3 to 32 % |

The depth at a row's left end is a whole number, and the step across the row is cut to
1/256 from the row's two ends. Two cuts of one surface therefore land a step apart.

A game that draws a surface in two passes with the same triangles is safe. One that cuts
the passes differently would show dots or streaks, as on the shader path
([2026-12-29](2026-12-29-two-passes-cut-apart.md)).

## Next, if a game shows it

Take depth from the triangle's plane at each row's first pixel, with fraction bits kept.
That changes the pinned hashes of the host tests and costs time per triangle, so it wants a
game that needs it first.
