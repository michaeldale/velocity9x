# GTS 250, 9500 GT: textures stretched into stripes, the sampler cache is never flushed

Date: 2026-12-30. Status: fixed, measured on a 9500 GT (`b6deb8d94`); not yet run on the
GTS 250 that has the report, and no game run.
GitHub 100, the first G92 to run the driver, on test build `1b12060d6`.

## What is seen

Quake III demo, 1600x1200x32: from some spots walls, floor and pillars are right for
one tile and carry its last row or column on from there
([stripes](../probe/github-100-gts250-first-run-2026-12-30/quake3-stripes.jpg)); a few steps
on everything is right
([clean](../probe/github-100-gts250-first-run-2026-12-30/quake3-clean.jpg)). That is what
clamping draws where the texture should repeat.

Streaks were filed for the GeForce 210 on
[2026-11-16](2026-11-16-gt218-quake3-wall-texture-streaks.md); see below, they may be another
fault.

3DMark 2001 SE's Lobby has
[figures' shadows high on a wall](../probe/github-100-gts250-first-run-2026-12-30/3dmark2001-lobby.jpg),
one above another. A shadow repeating where it should be clamped would look so; that it
is this fault is a guess, and what the scene should show there was not compared.

## Cause

Each textured draw rewrites the card's texture entry (TIC) and sampler entry (TSC) in the
same place. `v9x_nv50_push_d3d_state` then sent `TIC_FLUSH` only. The sampler, with wrap and
filter, could stay the one of an earlier draw. The pixel shader path sends both flushes,
as Mesa does.

## Measured

`glwrap.c`: 192 quads a frame through OpenGL, some repeating, some clamping, one pixel of
each read back ([reports](../probe/nv50-sampler-wrap-2026-12-30/)). M-AM8SGR, 9500 GT:

| Clamping quads that repeated instead, 12 frames | `d9eb2c715` | `b6deb8d94` |
|---|---|---|
| Two textures in turn | 1,152 of 1,152 | 0 |
| One texture, its wrap changed in turn | 1,152 of 1,152 | 0 |
| 64 textures with mip levels | 1,056, and 64 repeating ones clamped | 0 |
| Half a frame repeats, then half clamps | 1,152 of 1,152 | 0 |
| One frame repeats, the next clamps | 0 | 0 |

So the first wrap of a frame held to its end, and what a view shows depends on what is
drawn first. That is why most views are right. The HD 5450 and HD 4600 read 0 throughout.

`V9XGLP` has asked the same since November (`WrapAfterClampOk`). It read 0 on the 9500 GT
[on 2026-12-01](../probe/1.2.0-release-checks-2026-12-01/g96/glp-V9XGLP.INI) and in the
1.14.0 checks, and 1 now. The probe did not judge that line, so its verdict was PASS and
nobody saw it. It does now: `WrapResult` names a wrong wrap, a quad not drawn or another
colour, for both directions, and a wrong wrap fails the probe.

**The GeForce 210 is not the same.** It read `WrapAfterClampOk=1` without the flush, and the
flush was left out for that reason
([record](../decisions/2026-11-16-gt218-tiled-64k-pages.md)). That chip gets it now too; whether it
changes anything there is not known.

The release probes on the 9500 GT read as before the change, V9XD32's one failure included.

## Fix

`TSC_FLUSH` beside `TIC_FLUSH`. `test_nv50_d3d.c` failed without it. Sent on the
GeForce 210, 9500 GT, 9800 GT and GTS 250, which share the code.

## The owner's other reports

- **Slow desktop:** at 1024x768x32, where that build copied windows with the CPU. 1.14.0 has
  `55c3385f5`, which copies them on the card. Not run on a G92, and the card stays at its
  start-up clocks.
- **Nature, lines along the bottom:** open, no picture of it. `V9XHW.INI` has
  `VSync=always-off`, so it may be tearing. To ask: the same with vsync at its default.
