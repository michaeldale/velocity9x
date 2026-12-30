# GTS 250, GeForce 210: textures stretched into stripes, the sampler cache is never flushed

Date: 2026-12-30. Status: fixed in source, **not run on a card**; the cause is by reading.
GitHub 100, the first G92 to run the driver, on test build `1b12060d6`.

## What is seen

Quake III demo, 1600x1200x32: from some spots walls, floor and pillars are right for
one tile and carry its last row or column on from there
([stripes](../probe/github-100-gts250-first-run-2026-12-30/quake3-stripes.jpg)); a few steps
on everything is right
([clean](../probe/github-100-gts250-first-run-2026-12-30/quake3-clean.jpg)). That is what
clamping draws where the texture should repeat.

The same was filed for the GeForce 210 on
[2026-11-16](2026-11-16-gt218-quake3-wall-texture-streaks.md), cause unknown.

3DMark 2001 SE's Lobby has
[figures' shadows high on a wall](../probe/github-100-gts250-first-run-2026-12-30/3dmark2001-lobby.jpg),
one above another. A shadow repeating where it should be clamped would look so; that it
is this fault is a guess, and what the scene should show there was not compared.

## Cause

Each textured draw rewrites the card's texture entry (TIC) and sampler entry (TSC) in the
same place. `v9x_nv50_push_d3d_state` then sent `TIC_FLUSH` only. The sampler, with wrap and
filter, could stay the one of an earlier draw. The pixel shader path sends both flushes,
as Mesa does.

What speaks for it: the owner's log has all 214,902 batches drawn by the card, none
refused, no engine fault. What it does not explain: why most frames are right although
no draw ever flushed that cache.

## Fix

`TSC_FLUSH` beside `TIC_FLUSH`. `test_nv50_d3d.c` failed without it. Fixed for the
GeForce 210, 9500 GT, 9800 GT and GTS 250, which share the code.

## The owner's other reports

- **Slow desktop:** at 1024x768x32, where that build copied windows with the CPU. 1.14.0 has
  `55c3385f5`, which copies them on the card. Not run on a G92, and the card stays at its
  start-up clocks.
- **Nature, lines along the bottom:** open, no picture of it. `V9XHW.INI` has
  `VSync=always-off`, so it may be tearing. To ask: the same with vsync at its default.
