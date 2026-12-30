# Radeon: a full-width picture moved down over itself repeats one strip

Date: 2026-12-30. Reported on M-VEYK4N (Ryzen 9 5900HX, `1002:1638`, GitHub
issue 27), reproduced on the HP t630 (R7E, `1002:9874`).

Status: FIXED, `02b9fd2e5`, measured on both PCs and confirmed by the owner in the
game. No HD 5000 to HD 7000 card has run it.

## Reported

The owner of M-VEYK4N, on `930bc2df4`: Settlers IV shows "many graphical
glitches", "triggered when moving fast with keys". Their screenshot, 1280x1024,
has the lower half of the map as one strip about 60 pixels high, repeated down
to the edge.

## Cause

`v9x_eg_dma_plan_copy` turns a rectangle whose rows follow each other without a
gap into one linear copy. It did that for a move down over itself too. The
engine copies a long run front to back, so it reads rows it has already written.
A rectangle with a gap goes row by row, bottom-up, and was right.

The write probes had tried an overlapping copy of a few dwords, which came out
as memmove, and the plan rested on that. The Carrizo record lists "a copy
overlapping downward" as not measured. The host tests modelled every copy as
memmove, so they could not fail.

## Measured on the t630, `49a837795`

`overlap.c`, 16 bpp, a surface 800 wide with a pitch of 1,600:

| Rectangle | Moved by | Wrong pixels |
|---|---|---|
| Full width | 60 down | 224,000, from row 120 |
| Full width | 1 down | 1,280, from row 17 |
| Full width | 60 up, 1 up | 0 |
| 780 wide | 60 down, 60 up, 60 down and 2 across | 0 |

An odd move sideways goes to the CPU and is slow instead of wrong
([record](2026-12-29-cezanne-settlers-iv-with-the-mouse.md)). That fits the
owner seeing the glitches with the keys and the slowness with the mouse.

## The fix

A move down over itself is never one run. The host tests now copy a long run
front to back in stretches, as the t630 does; five checks fail on the old
planner and none on the new.

The planner serves every Radeon on `eng_eg.c`, `eng_vi.c` and `eng_soc15.c`: the
HD 5000 to HD 7000, the GCN cards and the Cezanne. Only the t630 has shown the
fault under test.

Files: [`../probe/settlers-iv-drag-2026-12-30/`](../probe/settlers-iv-drag-2026-12-30/).

## With the fix

`overlap.c`, all eight rows, wrong pixels:

| PC | Before | `02b9fd2e5` |
|---|---|---|
| t630 | 224,000 and 1,280 in two rows | 0 in every row |
| M-VEYK4N | 224,000 in one row (60 down) | 0 in every row |

A full-width move down takes 48 microseconds there instead of 25, as it is now a
packet a row. The owner in Settlers IV: "no graphical glitches. Now It works."

The release probes pass on both but for V9XD32 `/bpp16` row T26, which fails with
plain main too ([record](2026-12-29-hd5450-no-32-bit-device-in-a-16-bit-mode.md)).

## Owed

An HD 5000 to HD 7000 card, with `overlap.c`.
