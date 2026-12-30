# Software Direct3D uses a texture's smaller levels

2026-12-30, i5-4570 on the `vbe` package, boot 704, 1024x768x16. The build was the working
tree on `c251d2ba6` with the change this record is committed with; "before" is that
commit's code (boot 702). Evidence:
[vbe-mip-levels-2026-12-30](../probe/vbe-mip-levels-2026-12-30/).

## The change

- A Direct3D texture's levels are handed to the CPU rasterizer, found through the attached
  surfaces, when the minification filter asks for them
  (`v9x_d3d_state_mip_select`). The four mip filter caps are claimed. Only the top level
  was read before, so distant ground was grainy.
- **The level is chosen once in eight columns**, at the first pixel drawn in each, on the
  perspective path. It was chosen at every pixel, by OpenGL and Glide alone. Both texture
  units share the blocks.

A bilinear pixel of a receding floor, best of 25 on the development PC:

| ns a pixel | chosen at every pixel | once in eight columns |
|---|---|---|
| no levels | 32 | 34 |
| nearest level | 52 | 37 |
| two levels blended | 69 | 54 |

Draws without levels pay about 2 ns for the change. The pictures of that floor hash the
same either way, its level being constant along a row. On a surface that crosses a
level inside eight columns the choice lags. A host test drew one, a quad four times as far
away at its other side 32 pixels on, and expected level 3 where it now gets level 1; the
test and the rasterizer's contract were changed to say so.

## Measured

| | before | after |
|---|---|---|
| V9XD32 T21, four levels by size | skipped, not claimed | PASS |
| V9XDDP `D3DMipmapLevelSelectOk`, `D3DTrilinearBlendOk` | 0, 0 | 1, 1 |
| V9XDDP `ChainAOk` to `ChainEOk`, `ChainRowsOk` | 0 | 1 |
| Half-Life's spawn view, mean difference from the HD 4600, of 255 | 3.6, 2.9, 3.5 | 2.2, 1.7, 2.3 |
| Half-Life mwd5, 400x300 window, fps | 29.7 | 28.0, then 30.0 |
| Ballance's menu, flips a second | 13.9 | 13.7 |

- V9XGLP's results are unchanged. 3DMark 2000's first scene is whole in ten frames; its
  counter reads 3 to 4, as before.
- The host test of the filter rule failed on a stub first. The full gate passed.
- Ballance's "before" is boot 701's, which lacked the repeat fix.

## Not right yet

- A distant wire fence in Half-Life is closed where the HD 4600 leaves a few holes: the
  same smaller level, taken slightly sooner. Taken to be the rounding of the choice; not
  looked into.
- One filter serves inside a level for near and far, the magnification state's.
- The application's level-of-detail bias is not read on this path.

## Not shown

- No game was played, and no OpenGL game run, though the choice of level changed there too.
- The build that shares rows between cores compiles with this and was not run.
- No other card.

The PC was put back and matches (boot 705).
