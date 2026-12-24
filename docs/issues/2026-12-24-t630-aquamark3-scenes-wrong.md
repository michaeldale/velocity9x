# AquaMark 3's test scenes are drawn wrong on the t630

Status: open, cause unknown. Seen on one machine, one build.

HP t630 (R7E Carrizo `1002:9874`), Windows 98 SE, boot 81, HAL `d7914d7c`
(1.11.0), 1024x768x32.

## What was seen

Four frames taken by the driver's grab, 40 flips apart, about four minutes
into the test
([one](../probe/t630-aquamark3-2026-12-24/frame-wrong.png)). All four are alike:
the screen is split at 512 and 384 into quarters. The upper left holds a
blocky, enlarged picture; the upper right is flat white; the lower half is
flat dark. The menu and the results page, on the same build, are right.

Nothing stopped, and no draw was refused.

## What is known

- The frame begins by clearing and drawing into a 1024x1024 target, then goes
  to the screen ([list](../probe/t630-aquamark3-2026-12-24/frame-state-list.txt)).
  The list holds states, targets and clears only: no vertex shader draw is in
  it, so it does not show which draw covers the screen.
- The build has neither of the day's two GCN fixes: `2ebdace6` (oD0, oD1 and
  oFog held to 0..1) and `0ee8ffba` (a cache sync for each DrawPrimitives2
  call). The first could explain the white. Neither obviously explains the
  quarters. Not tested.

## Next

Run main's HAL on the t630 and grab the same frames. If the quarters stay,
look at how the 1024x1024 target is sampled.
