# Point lists past 8,192 points are drawn where they lie on GCN

Asked: which 3DMark03 draws still copied their vertices on the R3E, where
the copy (`v9x_d3d_vi_arena_bytes`) was 38 to 46 % of the samples in one
stretch of the game tests ([record](2026-12-26-mullins-clock-pool-cache.md)).

## The cause

Point lists longer than 8,192 points. The HAL's counters after that run:

| Counter | Value | Meaning |
|---|---:|---|
| `vb-draws`, first | 1,625,440 | shader draws read in place |
| `vb-why`, second | 1,239 | refused for the primitive |
| `vb-draws`, third | 640 | refused for a stream not placed |
| the other reasons | 0 | |

Points are drawn as two triangles whose corner indices are 16-bit, so one
piece holds 8,192. A longer list was refused in-place drawing and went to
the copy path, which cuts it in pieces but first reads its vertices with the
CPU. Since `fc5de1e3` the buffers lie in write-combined video memory, which
the CPU reads uncached. The t630's 1,160 "scaled, or past one piece"
lists in the [22 December record](2026-12-22-gcn-resident-vb-drawn-in-place.md)
were the same.

## The change

`v9x_d3d_vs9_resident_points` draws such a list in place in pieces, each
from its own first vertex in every stream. The piece length is
`v9x_vp_point_piece`, host-tested. Fixed function's scaled points stay
refused, as before. All GCN chips share the code; the Cezanne has not run
it.

## Measured

A new V9XD9 `/hwvs` row, `HwvsVbPoints`: 20 draws of 20,000 points from
vertex 5 of a write-only buffer, checked at the first point, both sides of
the first cut, the last point, and one empty place. Time to the end of the
drawing:

| Machine | `33db6a62` | This change |
|---|---:|---:|
| R3E (Mullins, GCN 2), M-JJN1ZZ | 1,382 ms | 25 ms |
| R7 250 (Oland, GCN 1), 4570 | 1,262 ms | 15 ms |
| R7E (Carrizo, GCN 3), t630 | 782 ms | 28 ms |

The row passes before and after. On all three, V9XD9 158 PASS, `/hwvs` 69
PASS, `/lost` 4 PASS, 0 FAIL.

3DMark03 under V9XPROF on the R3E, boot 80: the copy is gone from the
stretch (from 46 % at 170-185 s to no sample in the 40 most frequent
functions at 170-190 s), and no draw was refused for its primitive. **The
score did not rise: 1494, against 1511 before.** The time went to waiting:
the fence and the flip are 69 % of that stretch, 31 % before. The GPU
limits it there.

On the t630 3DMark03 completed at 2821, with ten frames grabbed and nothing
wrong seen in them. Which effect the long lists draw was not identified, so
the frames do not show it by name.

The full local gate (`run-checks.ps1`) passed.

## What is left

The copy, and a worse case of the same read, remain in 3DMark03's CPU tests,
where the application transforms the vertices:
[issue](../issues/2026-12-26-gcn-cpu-reads-placed-vertex-buffers.md).

Evidence: `docs/probe/gcn-long-point-lists-2026-12-26/`.
