# GMA 950, DirectX 8: a triangle reaching past 4096 pixels is not drawn

Date: 2026-12-23. Status: open. Measured on the GMA 950 netbook; the cause
is from reading the source.

Evidence:
[`../probe/flat-shading-2026-12-23/gma950/`](../probe/flat-shading-2026-12-23/gma950/),
sections `Test.Draw.GuardBand.*` of the DirectX 8 reports.

## Seen

One indexed call draws a triangle reaching 4000 pixels past the 640x480
target, its long edge through the centre, and a small one on screen.

| Path | DirectX 8 | DirectX 9 |
|---|---|---|
| XYZRHW, fixed pipeline | **large triangle missing** | drawn |
| XYZRHW, ps.1.1 | **large triangle missing** | drawn |
| vs.1.1 and ps.1.1 | drawn | drawn |

The small triangle is drawn in every case. It is the same at 16 and 32 bpp,
and with the build before the flat-shading change (`before/`), so that
change did not cause it. The HD 4600, the VMware guest and the t630 draw it
in DirectX 8.

## Cause, by reading (at cae2df91)

The triangle's furthest corner is at x = 4320. Gen3's `coordinate_limit` is
4096 (`d3d_i9xx.c`), and `v9x_d3d_draw_list` hands that to the list builder
as `guard_limit`, which drops a triangle past it. The DirectX 9 path on
Gen3 cuts one instead. The HD 4600's limit is 8192, which this triangle
does not reach; a larger one may be lost there too.

## Not known

- Whether any game shows it. The driver tells DirectX 6 and later programs
  its guard band, and one that reads it clips first.
- Whether DirectX 5 to 7 programs lose the triangle as well. They use the
  same list builder.

## To do

Cut the triangle to the limit in the list builder, as the DirectX 9 path
does, instead of dropping it; then re-run `DB3D8 /dx8 /only:Draw` on the
GMA 950.
