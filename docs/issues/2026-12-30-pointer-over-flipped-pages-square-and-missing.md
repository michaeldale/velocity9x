# The Windows pointer over a program that flips: a black square, or no pointer

Date: 2026-12-30. Status: open. The square and the missing pointer are measured
on the HP t630 (R7E, `1002:9874`), driver `02b9fd2e5`. No driver code changed.

## Reported

The owner of M-VEYK4N (Cezanne, `1002:1638`), Settlers IV on `02b9fd2e5`: the
pointer "changes for a frame to a black or white square then back. Most times it
flickers to invisible"
([record](2026-12-29-cezanne-settlers-iv-with-the-mouse.md)).

The game sets its normal pointer with SetCursor (`GfxEngine.dll`, 18C0F9A0h) and
draws only a zoom and a move pointer itself. So the pointer is the one this
driver draws into each page at its flip
([plan](../plans/pointer-over-flipped-games.md)).

## The test

`flipptr.c`: 640x480x16, two or three pages of one colour, 240 flips a case. It
reads the pointer's 32x32 cell in the page the driver's own record says is
shown, and in the page before while GetFlipStatus still says the flip is not
done. A program's first two seconds show the driver's start-up logo and no
pointer, so it waits those out.

## 1. A square of black, in GDI's page

On the t630, GDI's page being the one at offset 0. The arrow alone is 105
pixels, 47 black and 58 white:

| Case | In GDI's page | In the other pages |
|---|---|---|
| Two pages, shape changing each frame | first seen 568 pixels: 510 black, 58 white | no pointer |
| Two pages, pointer moving | first seen 720 pixels: 662 black, 58 white; differs in 117 of 118 frames | no pointer |
| Three pages, moving | the arrow, 105 pixels | no pointer |
| Two or three pages, still | no pointer | no pointer |

A guess, by reading: the DIB Engine draws and lifts its pointer in the screen
shadow, and the driver copies that block out, 48 x 34 pixels, over a page that is
the program's now. What is around the pointer there is whatever the shadow last
held.

## 2. No pointer at all where flips are queued

`v9x_flip_body` draws the pointer only where the engine does not queue its flips,
as a queued frame may still be drawing. The GCN cards queue
(`v9x_eg_queues`), and in the still cases above the t630 has no pointer in any of
237 pages. So a full-screen program that flips and relies on the Windows pointer
has none there, but for what GDI puts in its own page. The HD 4600 queues too, by
reading; not run.

## 3. Gone for part of a refresh: not shown yet

By reading, `v9x_flip_cursor_put_back` takes the pointer out of the old page at
the Flip call, before the new page's address is written. Where the card takes the
address at the next vertical blank, the old page is on screen until then, without
its pointer. The Cezanne's display does (`v9x_dcn21_set_display_start`).

The HD 5450 does not show it: with a first version of the test, no flip was still
pending afterwards and the pointer was in all 237 pages of the case whose page
addresses that version had right. The t630 has no pointer to lose. So this needs
M-VEYK4N, or another card that latches and does not queue.

Files: [`../probe/pointer-over-flips-2026-12-30/`](../probe/pointer-over-flips-2026-12-30/).

## Next

- `flipptr.c` on M-VEYK4N.
- Whether a copy out of the pointer's block belongs in a page a flipping program
  owns. FS98's fixes rest on that path
  ([record](2026-12-09-fs98-flip-cursor-trail.md)), so V9XCURSQ has to stay clean.
- The pointer on queued flips.
