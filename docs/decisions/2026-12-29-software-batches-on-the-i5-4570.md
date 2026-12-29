# The software renderer's small batches are not where the time goes

2026-12-29, i5-4570 (HD 4600, Windows 98 SE), boot 679. Software engine forced
with `Direct3D=2`, everything on one core, no VelocityCore. HAL built from
`3c01e1b1c` with `V9X_SOFT_CENSUS=1`. 3DMark 2000 at its default settings, 243
seconds and 132 flips from its first batch, then ended. One run. Evidence:
[soft-queue-census-4570](../probe/soft-queue-census-4570/).

This is step 2 of [the batch queue plan](../plans/software-d3d-batch-queue.md),
which stops if batches too small to share take under 10 % of the time.

## Measured

| Pixels a triangle, average of the batch | Batches | Triangles | Time | Cycles a pixel |
|---|---|---|---|---|
| to 8 | 8,238 | 399,325 | 0.5 % | 2,643 |
| to 16 | 3,249 | 153,636 | 0.5 % | 1,940 |
| to 32 | 3,645 | 157,595 | 0.9 % | 1,784 |
| to 64 | 3,996 | 166,944 | 1.7 % | 1,666 |
| to 128 | 3,607 | 144,458 | 2.9 % | 1,701 |
| to 256 | 2,992 | 110,593 | 4.9 % | 1,881 |
| to 1,024 | 4,480 | 122,827 | 15.6 % | 1,978 |
| over 1,024 | 3,396 | 61,489 | 62.1 % | 1,929 |

- The engine is 89.0 % of the time. Everything else is 11.0 %.
- Batches the trial keeps on one core are 70 % of all batches and 78 % of all
  triangles, and **6.5 % of the time**.
- Making vertices costs 310 to 510 cycles a triangle, under 0.1 % of the time.
- 59 % of `DrawPrimitives2` calls draw no batch or one, 18 % two, 23 % more.

Pixels are the triangles' area, so ones hidden by the depth test are counted.

## What it means for the queue

**Stop.** 6.5 % is under the bar. The share would grow once the trial shares the
rest: to 17 % if that were free and perfect. Even then a queue with no cost of
its own could make the whole at most 1.15 times faster than the trial, and stage
A, which joins batches within one call, finds one batch or none in most calls.

This is one benchmark. A game made of small triangles could differ, and the plan
asked for one; none was run.

**Measured the same evening:** video memory reads are the cost, texels most of
all ([record](2026-12-29-software-renderer-waits-for-video-memory.md)).

## What it disputes

The plan took the wait and the repeated set-up for the cost of small triangles.
They are real on the development PC, where a pixel is cheap. Here a pixel costs
about 1,900 cycles whatever the triangle's size, and set-up vanishes beside it.

`bench.c` drew bilinear, depth-tested pixels on the development PC, from
ordinary memory, in about 30 ns each. Here a pixel takes about 600 ns. The
processors differ, but not by twenty times. The likely cause is reading depth,
texels and blended colour back from video memory: this PC read it at 35.5 MB/s,
and at 216.7 MB/s write-combined
([2026-10-28](2026-10-28-haswell-pat-write-combining.md)). That was not measured
here; which of the reads costs most is not known.

`D3DSoftSysMem` is not a way to find out with a game: DirectDraw did not put
Final Reality's textures in system memory when it was allowed to
([2026-09-11](2026-09-11-d3dsoftsysmem-buys-final-reality-nothing.md)).
`V9XSOFT.EXE` times the rasterizer against both kinds of memory and has not been
run on this PC.

If it is so, drawing from ordinary memory may gain more on one core than four
cores do now, and would leave the four cores something worth sharing. It is also
what the plan before the trial assumed.

The driver files and SYSTEM.INI were put back afterwards and match (boot 680).
