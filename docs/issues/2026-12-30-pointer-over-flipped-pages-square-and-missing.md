# The Windows pointer over a program that flips: a black square, or no pointer

Date: 2026-12-30. Status: open. The square (1) is fixed and measured on the HP
t630 (R7E, `1002:9874`); no other PC has run the fix. The missing pointer (2) is
measured there and not fixed. The pointer gone for part of a refresh (3) is not
shown yet.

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

### Cause

The test was changed to give every frame its own colour, so an old pixel tells
its age. On `02b9fd2e5` the moving arrow stood in strips 2, 4, 6 and 8 frames old
(`flipptr-t630-02b9fd2e5-frames.txt`), and the driver's own copy held the same.
The first guess here, that the driver copied out whatever its copy last held, was
wrong: it did read the page back, only too early.

1. The DIB Engine saves 48 x 34 pixels before it draws the pointer.
2. The program paints its next picture over them.
3. At the next move the driver read the page back, and then the DIB Engine put
   its old save over that. Where the old and the new block overlap it takes the
   new save from the old one, not from the screen (`DIB_MoveCursorExt`, read from
   the t630's DIBENG.DLL), so a shape changed in place handed the same block on
   from draw to draw until it was black.
4. The driver copied the result into the program's page.

### Fix

Under a program that holds the screen the driver first has the DIB Engine lift
the pointer alone, with an empty cursor exclusion. Pixels the program has written
since the pointer was drawn, those where page and copy differ, are kept
(`v9x_shadow_lift_mark` and `v9x_shadow_lift_keep`; the host test failed in 12 of
12 such cases before the rule was written). Only then is the new pointer drawn;
with none on screen the DIB Engine saves from the screen. The pointer the HAL
draws into this page at a flip is now remembered in the shared block, as for the
other pages, and the 16-bit side takes it out first.

Inside a drawing bracket, or while DirectDraw holds the screen busy, the old
order stays.

| t630, 237 frames a case | `02b9fd2e5` | `603933633` |
|---|---|---|
| Two pages, shape changing: most pixels in the pointer's cell (the arrow is 105) | 750 | 105 |
| Two pages, moving: frames in GDI's page that were not the arrow alone | 117 of 118 | 1 of 118 |
| All six cases: frames with an older picture within 48 pixels | not counted | 1 of 1,422 |

In that one frame the whole 32 x 32 around the arrow was two frames old, and its
log has one read-back more than the others. Not explained; a second cursor call
arriving during the first, or the page read before the card had filled it, would
both look so.

`V9XCURSQ`, which guards the FS98 fixes on the same path, has the same verdicts
before and after, `Case640Copy` HIDDEN included, which it reports and does not
fail. FS98 itself has not been run on the fix. The HAL's own part, its pointer
in GDI's page, is not exercised on the t630, whose flips are queued.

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

- `flipptr.c` on M-VEYK4N. It is refused unless built for the driver it runs on:
  the shared block grew with this fix.
- The fix on a card whose flips are not queued (HD 5450, M-VEYK4N), and FS98.
- The pointer on queued flips.
