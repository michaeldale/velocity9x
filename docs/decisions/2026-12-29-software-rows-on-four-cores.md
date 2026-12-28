# The software renderer on four cores: up to four times one core

2026-12-29, i5-4570 (HD 4600, Windows 98 SE), software engine forced with
`Direct3D=2`. VelocityCore 0.1.0 as published. HAL build `vcsoft-spare`, the
tree of this commit. Evidence:
[velocitycore-4570-2026-12-29](../probe/velocitycore-4570-2026-12-29/).

## What was built

Each core draws every fourth row of a triangle, straight into video memory.
Core 0 takes its share too, and a batch ends when all cores have finished it.

VelocityCore gives a program one worker fewer than it has and keeps the last
for jobs, so two long-running workers were all the i5-4570 allowed. The last
worker now takes its rows as a job, per batch, for batches of 20,000 pixels or
more (`VelocityCoreJobPixels`; the figure is a guess, not tuned). Batches under
that use three cores. If it has not begun when its rows are needed, core 0
draws them.

Small work stays on one core: batches under 1,000 pixels, or under 128 pixels
a triangle on average.

A HAL built without `V9X_VELOCITYCORE_ROOT` links none of this. That is every
normal build.

## Measured

One core is the same HAL with `VelocityCore=0`. DB3D, millions of cycles per
iteration, median of three runs. "One core again" is the control after the
four-core boot.

| Test | One core | Four cores | One core again | Four, of one |
|---|---|---|---|---|
| Fill, Gouraud, full screen | 10.540 | 2.838 | 10.544 | 27 % |
| Fill, 16-bit texture, bilinear | 586.4 | 139.6 | 585.6 | 24 % |
| Triangles, `TriSize.256` | 8.607 | 4.462 | 8.651 | 52 % |
| Triangles, `TriSize.64` | 3.913 | 3.914 | 3.895 | 100 % |
| Triangles, `TriSize.16` | 2.054 | 2.063 | 2.050 | 100 % |
| Triangles, `TriSize.1` | 1.291 | 1.299 | 1.291 | 101 % |

3DMark 2000 at 1024x768, frames a second from the driver's flip count, over the
first seconds after its first frames:

| | One core | Four cores, two runs |
|---|---|---|
| First 25 s | 0.59 | 2.20, 2.14 |
| First 97 s | 0.49 | 1.47, 1.46 |

That is 3.7 and 3.0 times. The scenes may not match at equal times: a slower
run may skip animation or may lag behind it, which was not checked.

**Pictures.** 179 DB3D frames compared by CRC. 55 differ between one core and
four, and 54 between the two one-core runs. All of them are in the Cube and
Cull tests, which do not repeat even on one core, so they say nothing about
sharing. Every other frame is identical.

No worker failed in any run (`Lost=0`), and the job worker was never late
(`SpareLate=0`).

## What this disputes

[The plan](../plans/w9xsmp-review-improvements.md), Part 4, said that several
cores reading the same aperture will not multiply, and so bands must be drawn
in system memory and copied out. On this PC they do multiply. Its step 3 can
work in place here. System memory may still be faster; it was not tried.

The textured fill is a little better than four times. No cause was looked for.

## Open

- **One of three 3DMark runs stopped drawing** after about 24 s, the first run
  after a restart. 3DMark was still running, its Direct3D context had been
  closed in the normal way, and no worker had failed. The PC's wireless
  adapter opens a window after each start, which could have taken the focus.
  That is a guess: no screenshot was taken, and one core was not tried at the
  same moment after a restart.
- Killed programs leave `Shared=0` in `V9XVC.INI`, because the counts are
  written when a context closes. So the two full 3DMark runs have no counts.
- 1.5 frames a second is not playable. The gain matters where the software
  engine is all there is, which is mostly the `vbe` package. That was not run.
- Only this PC was measured. The driver files, SYSTEM.INI and VelocityCore
  were put back afterwards (boot 647).
