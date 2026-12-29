# Copied modes make the software renderer about ten times as fast in 3DMark 2000

2026-12-29, i5-4570 (HD 4600, Windows 98 SE), the `vbe` package, everything on
one core. HAL with the batch counters (`V9X_SOFT_CENSUS=1`, tree of `3e86959c9`).
3DMark 2000 at 1024x768x16 for about 250 seconds, then ended. One run each.
Evidence: [soft-queue-census-4570](../probe/soft-queue-census-4570/), tags
`vbe-start` and `vbe-copied`.

Step 1 of [the plan](../plans/software-d3d-in-system-memory.md), which stops if a
copied mode is not at least twice as fast. **It goes on.**

## The two runs

| | Windows started at | 3DMark's mode | Draws in |
|---|---|---|---|
| `vbe-start`, boot 681 | 1024x768x16 | the starting one, `ScreenShadow=on` | video memory |
| `vbe-copied`, boot 682 | 800x600x16 | a copied one, `ScreenShadow=copy` | system memory |

Same driver files and settings. No code was changed for the speed.

## Measured

| | Starting mode | Copied mode | |
|---|---|---|---|
| Pixels a second | 1.47 million | 13.92 million | 9.5x |
| Draw calls a second | 44 | 481 | 10.8x |
| Triangles a second | 6,127 | 75,543 | 12.3x |
| Cycles a pixel, all | 1,940 | 197 | 9.8x |
| ... batches of 8 pixels a triangle and less | 2,515 | 973 | 2.6x |
| ... of 65 to 128 | 1,668 | 234 | 7.1x |
| ... over 1,024 | 1,959 | 172 | 11.4x |
| Flips a second | 0, declined | 4.7 | |

The faster run got further into the test, so the two did not draw the same
scenes. Cycles a pixel within one size of triangle is the fairest line. In the
starting mode the figures are those of the `intel-gma` package forced to software
the same evening (1,922 cycles, 0.54 flips a second), so the package makes no
difference there.

The benchmark behind the plan promised eleven times for depth-tested pixels.
Large triangles got it.

## What it means

- **On `vbe` a full-screen program gets this today** if its mode is not the one
  Windows started in. At the desktop's own size it does not, by a factor of ten.
  That is the plan's step 2.
- 4.7 frames a second is still slow. Four cores drew 3 to 3.7 times as fast in
  video memory; what they do here is not measured.
- **Small batches count again.** Those the four-core trial keeps on one core are
  15.5 % of the time here, against 7.6 %, over the 10 % at which
  [the batch queue](../plans/software-d3d-batch-queue.md) was stopped. With no
  cost of its own the queue could make the trial at most 1.31 times as fast.

## Not shown

- Pictures were not compared between the two runs.
- Whether textures were refused for want of room in the block was not read.
- `vbe-copied` started about 60 seconds after its restart instead of 180: the
  script read the clock file of the boot before. 3DMark sometimes aborts then; it
  drew to the end. The script is fixed and the fix has not run.

The PC's driver files, SYSTEM.INI and starting size were put back and match (boot
683). Windows had dropped its `[TTFontDimenCache]` section from SYSTEM.INI when
the size changed; the saved file went back whole.
