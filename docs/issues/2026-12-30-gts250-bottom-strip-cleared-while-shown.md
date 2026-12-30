# GTS 250: the bottom of the picture goes black in games with two pages

Date: 2026-12-30. Status: fixed in source, **the fix has not run on a card**; the cause is
measured on a 9500 GT. GitHub 100, build `b6deb8d94`, 1024x768x32.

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
lines before the head's own was the hypothesis; the next section measures it. Counters
([snapshot](../probe/github-100-gts250-second-run-2026-12-30/V9XSNA3.INI)): 12,833 flips, 11,215
clears that waited for one, no timeout. So the wait is there and ends too early.

Not known: whether the GeForce 210 and 9500 GT have it. The 210's was looked at in 16
samples in November, all whole.

## Measured

`nvline.c` reads 3DAh bit 3 beside the head's own line counter (616340h, nouveau
`nv50_head_rgpos`), and writes nothing. M-AM8SGR, 9500 GT, desktop 1280x1024, 72 retraces
([report](../probe/nv50-head-line-2026-12-30/nvline-9500gt-1280x1024.txt)):

| Line of the head's counter | |
|---|---|
| First visible line, from 610AE8h | 40 |
| **The port's retrace begins** | **1023, every time** |
| **and ends** | **1026, every time** |
| Last visible line, from 610AF0h | 1063 |

The port compares the VGA's line number with a counter that starts at the sync, not at the
picture. So it ends with 37 lines still to draw, near the strip's 40. The page on screen is
then given back.

Not run: other modes on this card (its owner had a program open), and the GTS 250. That the
new start address is taken at the head's blank is inferred: the strip shows the old page,
cleared, and not the new one.

## Fix

`v9x_nv50_in_vblank` asks the head's counter and its timing words
(`v9x_nv50_head_line_state`, host tested with the numbers above and the GeForce 210's of
November). Where they describe no running head it asks the port, as before.

- **GeForce 210, 9500 GT, 9800 GT and GTS 250.** The GT 630 and RTX 3080 flip through the same
  emulation and still ask the port; neither was measured.
- With two monitors on, head 0 is asked, whichever the port follows.

## Settled by the same report

The stripes in Quake III and the Lobby's shadows are gone, and windows move faster
([record](2026-12-30-nv50-stale-sampler-stretches-textures.md)).
