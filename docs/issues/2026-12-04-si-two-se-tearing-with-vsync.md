# FirePro W7000 and W9000 (Pitcairn, Tahiti): horizontal tearing in 3DMark 2001 SE with vsync on; the W4100 does not tear

Date: 2026-12-04. Status: **open; the reporter's frames (2026-12-04)
read as display underflow, not tearing (hypothesis 4). Not reproduced
here (no two-shader-engine GCN card in the lab).**
Reported on [GitHub issue 15](https://github.com/michaeldale/velocity9x/issues/15)
by lss4, comment of 2026-12-04, on 1.3.0 (`ati` package).

## Seen (reporter's words, no capture yet)

- **W9000** (Tahiti, `1002:6780`, PAT route, `OlandRingPat=00000400`):
  no tearing visible at 1024x768 with vsync on; slight tearing in some
  tests with vsync off; at 1920x1080 with vsync on "the horizontal
  tearing also becomes more apparent" as the frame rate rose.
- **W7000** (Pitcairn, `1002:6808`, PAT route): tearing at 1024x768 and
  1920x1080, vsync on and off; milder at 1024x768.
- **W4100** (Cape Verde, `1002:682C`, behind a PEX8112 PCI-to-PCIe
  bridge on an 865G, MTRR route, `OlandRingPat=00000000`): no tearing at
  either size, vsync on or off.

Scores recorded with the report, not compared (3DMark 2001 SE):

| Card | Vsync on, 1024x768 | Vsync off, 1024x768 | Vsync on, 1920x1080 | Vsync off, 1920x1080 |
|---|---|---|---|---|
| W9000 | 7221 | 9523 | 6130 | - |
| W7000 | 7867 | 10251 | 4819 | - |
| W4100 | 2587 | 2936 | 1912 | 2044 |

"Vsync on" is as the reporter set it; which setting (3DMark's option or
the Velocity9x settings page's `VSync`) is not known yet.

## Why it should not happen

A flip with vsync on writes `GRPH_FLIP_CONTROL` clear, which the display
controller takes at the next vertical blank, and the HAL holds the flip
until `SURFACE_UPDATE_PENDING` clears
(`2026-11-20-gcn-vsync-off-hretrace-flips.md`). A tear between two
finished frames should then be impossible with vsync on.

## Hypotheses (none tested)

1. **The flip is released before both shader engines finish the
   frame.** Pitcairn and Tahiti have two shader engines; the W4100's
   Cape Verde and the lab's Oland have one. If the end-of-frame wait
   covers only part of the work, the panel shows a frame still being
   drawn, which reads as a moving line. The reporter's description does
   not yet say whether the line joins two finished frames or cuts one
   unfinished one.
2. **PAT route.** The two tearing cards take PAT, the clean one MTRR.
   Write-combining should not change flip timing; listed because the
   reporter noted it.
3. **Vsync not in effect.** If `VSync` on the settings page overrides
   the application (a diagnostic `VSync=2` left set, for instance),
   "vsync on" in 3DMark would still flip at the next line.

## Frames from the reporter (issue 15, 2026-12-04 13:40)

Four camera photographs of the W9000 at 1920x1080 (videos too large to
attach). `VSync` on the settings page: "Game Decide" (on for 3DMark
2001), one frame with "Always off". The W7000 is said to be a little
worse and shows it at 1024x768 with vsync on too.

- Car Chase, vsync on, 72 fps: thin red lines from the car to the right
  edge, and a dotted line across the full width.
- Vsync on, 103 fps: rows of the HUD smeared across the screen.
- The loading screen during a fade: dashes trailing left of "Tests
  Completed".
- Vsync off, 160 fps: many more streaks; building edges trail lines into
  the sky.

What the frames show is not a tear. A tear is one boundary between an
older and a newer frame; these are many single scanlines whose pixels
are dragged sideways, on a near-still loading screen as well. That
weakens hypotheses 1 and 3.

4. **Display underflow (untested, the leading reading).** The display
   controller runs short of memory bandwidth mid-line while 3D work
   saturates memory, and repeats or drops pixels on that line. It fits
   the pattern: worse at 1920x1080 (more scan-out traffic), worse with
   vsync off (more 3D traffic), seen on the two fastest cards and not
   on the W4100. In the code: the SI path never programs DCE6 display
   priority or watermarks (Linux does in `dce6_program_watermarks`
   after every mode set), so they stay as the VBIOS left them for its
   VESA mode; and `si_clock_apply.c` raises engine and memory clocks
   from the VBIOS boot values. Neither is measured. A screen grab reads
   memory, not the scan-out, so it cannot show an underflow; only a
   camera can.

## Asked of the reporter (issue 15, 2026-12-04)

- Whether the line separates two finished pictures or cuts one
  unfinished one; a short phone video at 1920x1080 with vsync on.
- The `VSync` value on the Velocity9x settings page.
- A V9XTRACE report from the W7000 and the W9000 right after a run: the
  flip counters (held, taken at done, vsync overridden) show whether the
  flips waited for the blank.
