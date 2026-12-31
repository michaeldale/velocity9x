# The first games on software Direct3D: Ballance runs on it, Half-Life passes it over

2026-12-30, i5-4570, the `vbe` package built from `347d8083b` (boot 698), 1024x768x16
desktop. Compared with the PC's own `intel-gma` driver on the HD 4600 (boots 697 and 699).
Evidence: [vbe-first-games-2026-12-30](../probe/vbe-first-games-2026-12-30/).

## Ballance (one-level demo, 640x480 full screen)

- **Our renderer draws it.** V9XPROF: 79 % of samples in V9XHAL.DLL, 75 % in
  `d3d_raster`.
- **15.6 flips a second** at the menu, 164 in 10.5 s by the driver's counter.
- **The picture is the HD 4600's by eye**: cloud sky, textured level, additive flames,
  the translucent menu panel, lamps, the shiny dome.
- **One difference**: a dotted line one pixel wide along a corner of the sky box
  ([issue](../issues/2026-12-30-software-d3d-line-along-sky-corner.md)).
- Agent screenshots catch half-drawn frames (sky and dome alone). Ten consecutive frames
  saved by the driver as it presented them (`-grab:1x10`) are all whole.
- Only the menu and its moving scene were seen. Clicks, relative mouse moves and Enter did
  not start the level, as on 2026-12-14.

## Half-Life 1.1.1.0 (`-d3d`, timedemo mwd5)

- **Our renderer did not draw it.** In a window and full screen the time is in D3DIM.DLL,
  Microsoft's software Direct3D; V9XHAL.DLL has 0.8 % in a window, all of it copying
  finished frames ([issue](../issues/2026-12-30-half-life-passes-over-software-d3d.md)).
- 53.1 and 59.4 fps in a 400x300 window, 26.8 at 640x480 full screen, are Microsoft's
  figures. So are the bright streaks across its floors and walls. The HD 4600's driver
  gave 155.2 in the same window; that run was not profiled.

**Hypothesis killed by the profile:** the streaks were first taken for a fault of ours, the
lighting pass failing the depth test. Looking for it found that our rasterizer does have
that weakness, in a host program, though no game has shown it
([issue](../issues/2026-12-30-cpu-rasterizer-depth-depends-on-the-cut.md)).

**For the next run:** a picture does not say whose renderer drew it. Profile first.

## Not shown

- No level of any game was played on software Direct3D.
- Whether Ballance uses fog or specular was not checked.
- The build that shares rows between cores was not run.

The PC was put back and matches (boot 699). Half-Life's config, log and registry settings
are as before. Its SAVE folder gained two autosaves and lost the three `c0a0.HL?` files,
which the game itself clears when a map starts; `valve\V9XH.CFG` was left there.
