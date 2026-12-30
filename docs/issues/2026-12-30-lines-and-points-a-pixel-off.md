# Lines and one-pixel points up to half a pixel past a pixel's centre are drawn one pixel too far

Date: 2026-12-30. Measured on the GMA 950 netbook (W9QI2BE2), Windows 98 SE,
boot 547, driver 1.14.0 unreleased (`V9XHAL.DLL` CRC32 `ECDF87D4`), 640x480 at
16 bits, dispbench f1995ee.

Status: open. Cause by reading at `04ff996f4`. No fix tried.

## Measured

Lines and points 0.2 of a pixel past a pixel's centre, right and down. Direct3D
lights that pixel; Microsoft's reference rasteriser and a Windows 11 PC's own
driver do. Here the next one is lit:

- a horizontal line one row too low, an upright one a column too far right, points
  both;
- all 24 cases through DirectX 7 and all 27 through DirectX 9: lists, strips and
  points, indexed or not, transformed by the program or not;
- everything else about them is right: length, colour and flat shading.

Lines on whole pixels are right, which is what V9XD9's Line9 draws. Points larger
than a pixel are right.

## Cause

`v9x_dp2_line_quad` and `v9x_dp2_point_quad` (`src/display32/d3d/d3d_dp2.c`) make a
quad from the line to one pixel past it, [c, c + 1). For c a whole number that
holds c's centre and no other. For c = 7.2 it is [7.2, 8.2), which holds 8's.

The note in `d3d_dp2.h` says why it is not half a pixel either side: on the Rage XL,
which samples half a pixel on, a quad centred on row 150 lit row 149. Every engine
that draws its lines as these quads has this, by reading; none but the GMA 950 was
measured.

## Ways to fix it

1. Move the quad back by a little under half a pixel, say 7/16: whole numbers
   still hold their own centre, and 7.2 holds 7's.
2. Round the coordinate across the line to the nearest pixel first. Right for
   points and for level and upright lines, wrong for slanted ones.

Whether the first is right on the engines that sample half a pixel on needs
measuring there. No game is known to show it: a line a pixel off is easily missed.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId w9qi2be2-gma950-v9x -Environment metal -EndpointHost <guest> -Tools DB3D,DB3D8 -Db3dDepths 16 -Cases cases\C6.DBC
```

Fixed means no `drawn-elsewhere`.

Evidence: dispbench `docs/results/w9qi2be2-gma950-v9x`, run `20261230-153110`, the `.JNL`
files.
