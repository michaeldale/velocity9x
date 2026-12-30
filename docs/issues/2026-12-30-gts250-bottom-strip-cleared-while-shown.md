# GTS 250: the bottom of the picture goes black in games with two pages

Date: 2026-12-30. Status: open; the cause is a hypothesis, not measured. GitHub 100, build
`b6deb8d94`, 1024x768x32.

## What the owner saw

- 3DMark 2001 SE, all four games: a strip at the bottom flickers between black and the
  picture. In the Fill Rate test it stays black.
- The same with vertical sync at its default, on and off.
- **Gone with triple buffering.** Quake III, which shows its picture by a copy, never has it.

In the owner's phone video of Nature the strip is about 48 of 840 rows, near 5 percent or 40 of
768 lines. It is dark in one video frame of three, at 9 to 10 pictures a second, so about
once for each new picture
([four frames](../probe/github-100-gts250-second-run-2026-12-30/nature-bottom-four-frames.jpg)).

## What it points to

The page that a flip takes off the screen is given back while the monitor still draws its
last lines, and the program's clear is what they then show. With three pages the program
clears another one first. In Fill Rate every refresh has a flip, so it is always black.

The driver takes a flip as done at the end of the next retrace in the VGA status port
(3DAh bit 3). On this chip that port is the VGA emulation's. That its retrace comes some 40
lines before the head's own is the hypothesis; nothing here has compared the two. Counters
([snapshot](../probe/github-100-gts250-second-run-2026-12-30/V9XSNA3.INI)): 12,833 flips, 11,215
clears that waited for one, no timeout. So the wait is there and ends too early.

Not known: whether the GeForce 210 and 9500 GT have it. The 210's was looked at in 16
samples in November, all whole.

## To measure

The head's own line counter, 616340h + 800h for each head (nouveau `nv50_head_rgpos`: line in
bits 15:0, frame count above it), beside 3DAh bit 3, on the 9500 GT and on the GTS 250. If
the port is early, a flip is done when the head's counter says so.

## Settled by the same report

The stripes in Quake III and the Lobby's shadows are gone, and windows move faster
([record](2026-12-30-nv50-stale-sampler-stretches-textures.md)).
