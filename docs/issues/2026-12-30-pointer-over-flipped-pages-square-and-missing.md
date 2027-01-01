# The Windows pointer over a program that flips: a black square, or no pointer

Date: 2026-12-30. Status: open. The square (1) is fixed, measured on the HP t630
(R7E, `1002:9874`) and an HD 5450 (`1002:68F9`); what is left of it is a pointer
moved while the card is still painting the page. The missing pointer (2) is
measured on the t630 and not fixed. The pointer gone for part of a refresh (3)
was shown on M-VEYK4N and is gone from this test
there; its owner still sees a flicker and black squares.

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

On the HD 5450 flips are not queued, so the HAL draws its own pointer into every
page, GDI's included. Before is the driver that was installed, main's pointer
code with another branch's 3D work (boot 223); after is `603933633` (boot 224):

| HD 5450, 237 frames a case | Before | `603933633` |
|---|---|---|
| Two pages, shape changing: most pixels in the pointer's cell | 750 | 105 |
| Two pages, moving: frames with an older picture round the pointer | 114, at most 1,111 pixels | 2, at most 621 |
| Three pages, moving: the same | 75, at most 1,111 pixels | 31, at most 31 |
| Two or three pages, still | 0 | 0 |

The first version of that count took the crosshair, drawn inverted, for old
pixels: the 119 frames of the shape case in `flipptr-hd5450-603933633.txt` are
that. With it corrected a second run has 0 there, 1 frame of 773 pixels with two
pages and 33 frames of at most 31 with three
(`flipptr-hd5450-603933633-second.txt`).

### What is left

In the frames of the second run that were drawn out with three pages only the
top row of the pointer's cell is old; with two pages the upper rows are new and
the lower ones old. That fits the driver reading the page back while the card is
still filling it, and copying the old rows out behind the fill. The test moves the
pointer straight after it orders each fill, which is the worst case. The t630's one
frame would fit too: the whole cell was two frames old. Not proven by a run that
waits for the fill. The mouse interrupt cannot wait for the card.

`V9XCURSQ`, which guards the FS98 fixes on the same path, passes on both PCs, on
the t630 with the same verdicts before and after. `Case640Copy` HIDDEN is among
them, which it reports and does not fail. FS98 itself has not been run on the fix.

## 2. No pointer at all where flips are queued (fixed, see 5)

`v9x_flip_body` draws the pointer only where the engine does not queue its flips,
as a queued frame may still be drawing. The GCN cards queue
(`v9x_eg_queues`), and in the still cases above the t630 has no pointer in any of
237 pages. So a full-screen program that flips and relies on the Windows pointer
has none there, but for what GDI puts in its own page. The HD 4600
queues only while no pointer is shown (`v9x_hsw_flip_queues`), so it is not one of
them, as an earlier version of this record had it by reading.

## 3. Gone for part of a refresh: shown on the Cezanne, gone from the test

By reading, `v9x_flip_cursor_put_back` takes the pointer out of the old page at
the Flip call, before the new page's address is written. Where the card takes the
address at the next vertical blank, the old page is on screen until then, without
its pointer. The Cezanne's display does (`v9x_dcn21_set_display_start`).

The HD 5450 does not show it: with a first version of the test, no flip was still
pending afterwards and the pointer was in all 237 pages of the case whose page
addresses that version had right. The t630 has no pointer to lose. So this needs
M-VEYK4N, or another card that latches and does not queue.

`6d1a3464c` leaves the pointer in the old page until the flip is found done, and
takes it out there. What both pages' pointers cover is kept in the shared block
(`v9x_flip_cursor_retire`, `v9x_flip_cursor_settle`). It is safe only because
every draw into that page waits for the flip: fills and copies
(`v9x_blt_flip_guard`), locks (`v9x_lock_flip_guard`), Direct3D
(`v9x_d3d_flip_guard`, or the engine's own wait). A wait that runs out takes it
out before the draw goes ahead, and a copy that only reads the page takes it out
early. The host test failed 32 times on the old order, each time for a pointer
gone from a page still shown.

On hardware it is only known to do no harm. The HD 5450 (boot 225), which draws
these pointers but has no flip pending afterwards, has the pointer in all 237 pages
of all six cases and leaves none behind; `V9XCURSQ` passes there and on the t630
(boot 127). Pages with an older picture round the pointer: 22 of 1,422 on the
HD 5450, all with three pages moving, at most 95 pixels; 3 of 1,422 on the t630.
That is the read during the fill described under 1, and varies from run to run.

One game has run on it, the Far Cry demo on the HD 5450: 28.8 frames a second at
the level's start, 28.7 on main's 3D code before this change, and the two places
looked at are drawn whole. The rates are as reported by the session that ran it;
the counter in its four captured frames reads 6 to 23, with the capture running.
It draws no Windows pointer in the level, so it says
nothing about the pointer.

### On the card that has the fault

M-VEYK4N, Cezanne `1002:1638`, the same day, `02b9fd2e5` (boot 372) and then
`6d1a3464c` (boot 373). Pages still on screen whose pointer was already gone:

| 237 flips a case | `02b9fd2e5` | `6d1a3464c` |
|---|---|---|
| Two pages, still | 118 | 0 |
| Two pages, SetCursor each frame | 118 | 0 |
| Two pages, shape changing | 118 | 0 |
| Three pages, still | 158 | 0 |
| Two or three pages, moving | 0 | 0 |

- The square: at most 720 pixels in the pointer's cell before, 115 after; the
  arrow is 105.
- Moving, on the fix, up to 10 pixels in one row beside the pointer are two frames
  old in 114 of 237 frames with two pages, and up to 9 in 74 with three. In the
  frames looked at the driver's own copy holds a larger old block there. The run
  before painted every frame the same colour and could not see such pixels, so
  whether this is new is not known; nor is the cause.
- Release probes pass there but for V9XD32 `/bpp16` T26, which fails on main too.
- **The owner, on the fix, in Settlers IV:** "It's less flickering. But I saw it. I
  saw also black sqares." They saw both on the screen during this test as well,
  where the test read neither. It reads the pages in memory, so what is seen is
  between the page and the screen, or between two reads. Not looked into.

## 4. The black square still seen: the page being drawn, read and written back

`flipptr.c` paints each page once, in one colour, so what it can find beside the
pointer is an older colour. A game clears its page to black and then paints. So
`flipblk.c` does that, keeps the card busy with more clears in between, and moves the
pointer while the card is at it, or after it is done. Black that is not the pointer's
own, and any older picture, within 60 pixels of it, 1.14.0's code:

| | GDI's page, black | GDI's page, older picture | Other pages |
|---|---|---|---|
| HD 5450, 2 pages, moved while drawing | 3 of 118, up to 83 pixels | 114 of 118 | none |
| The same, moved after the drawing | 0 | 0 | none |
| t630, 2 pages, moved while drawing | 3 of 118, up to 65 pixels | 113 of 118 | none |
| The same, moved after the drawing | 0 | 1 of 118 | none |
| Both, 3 pages, moved while drawing | 1 and 4 of 79 | 74 of 79 | none |

**Cause.** At each move the 16-bit side reads the pointer's block from GDI's page
into its copy, has the DIB Engine draw there, and writes it back, whether or not that
page is on screen. While the program draws its next picture into it, the card paints
between the read and the write, and the write puts the old pixels back: black, if the
page had just been cleared. A move takes 3.3 ms on both PCs, most of it slow reads of
video memory, so the gap is wide. Then the page is shown.

That this is what M-VEYK4N's owner sees fits what they describe and is not shown on
that PC. What `flipptr.c` left there, up to 10 old pixels, is the same fault.

**Way to fix it.** While a program holds the screen and shows another page than
GDI's, the pointer in GDI's page is seen by nobody until that page is flipped to, and
where flips are not queued the HAL draws the pointer into it then. So the 16-bit side
can leave the page alone and keep its own copy only. Where flips are queued (the
t630) the HAL draws none, and GDI's page is the only one with a pointer:
left alone, it would have none either, so section 2 has to be solved with it.

Not looked into: with GDI's page on screen a move takes the pointer out and draws it
again some way into those 3.3 ms, which by reading is a blink the eye may catch.

## 5. The fix for the square and the queued cards

- **The pointer calls leave every page alone while a program flips**
  (`v9x_shadow_cursor_rests`): never into a page that is not shown, and into the one
  shown only once eight calls came without a flip. A program that has paused there
  still has a pointer that follows the mouse.
- **What the pointer covers in a paused page goes into the HAL's record**
  (`v9x_shadow_keep_under`), so the HAL takes it out when that page leaves the screen,
  and a program that does not repaint keeps no arrow.
- **On the queued cards the pointer goes in when the page is handed to the display**
  (`v9x_flip_cursor_before_show`, from `v9x_eg_flip_release`): the card has drawn its
  last pixel there and the monitor has not had its first.

1.14.0's code before, a build of this branch after:

| `flipblk.c`, GDI's page, pointer moved while drawing | HD 5450 | t630 |
|---|---|---|
| Older picture round the pointer, 2 pages | 114 of 118, now 0 | 113 of 118, now 0 |
| Black round it, 2 pages | 3, now 0 | 3, now 0 |
| 3 pages, older picture | 74 of 79, now 0 | 74 of 79, now 0 |
| A move takes | 3.3 ms, now 0.04 | 3.6 ms, now 0.18 |

- `flipptr.c`: the t630's still cases had no pointer in any of 237 pages and have it in
  all now; both PCs read 0 in every column that counts a fault.
- Pages painted once, the program pausing with the mouse moving, then flipping on: one
  arrow in each of 22 and 31 pages, none left behind, and on GDI's page the pointer
  followed each time.
- `V9XCURSQ` passes on both, and the release probes read as on 1.14.0.

**The reporter's Cezanne, M-VEYK4N, 2026-12-31**, `6d1a3464c` before and `fcac8199a` after
([before](../probe/pointer-over-flips-2026-12-30/flipblk-cezanne-before.txt),
[after](../probe/pointer-over-flips-2026-12-30/flipblk-cezanne-fixed.txt)):

| GDI's page, pointer moved while drawing | Before | After |
|---|---|---|
| 2 pages: black round it | 3 of 118, up to 146 pixels | 0 |
| 2 pages: older picture | 114 of 118 | 0 |
| 3 pages: older picture | 75 of 79 | 0 |
| A move takes | 1.8 ms | 0.03 |

The pointer is in every page and follows in every pause. The release probes pass but for
V9XD32 `/bpp16`. The owner played Settlers IV on it the
same day: "no flickering anymore. Settlers IV is completly fixed."

Not run: any other game, 32 bpp in these tests, and the `nvidia` and `vbe`
packages, which share the 16-bit half. Intel's has none of this and is worse off:
[its own record](2026-12-30-intel-hd-pointer-over-flipped-pages.md).

Files: [`../probe/pointer-over-flips-2026-12-30/`](../probe/pointer-over-flips-2026-12-30/).

## 6. No pointer in 256 colours (fixed), and none over a program that does not flip (open)

M-VEYK4N's owner, Anno 1602 on `9c6a3187a`, 2026-12-31: "Working!!!! But I have the same mouse
flickering like in settler IV before". 256 colours are new on that card
([record](2026-12-31-no-256-colours-on-newer-radeons.md)).

`ptrd.c` is `flipblk.c` at either depth, with programs that do not flip added. The t630:

| 640x480 | 8 bpp before | 8 bpp after | 16 bpp, both |
|---|---|---|---|
| Flips, five cases: pages without the pointer | all of 237 each | 0 | 0 |
| Painted once, pauses: pages without / with more than one arrow, of 53 | 37 / 14 | 0 / 0 | 0 / 0 |
| A new picture copied or written onto the page shown, six cases: reads without the pointer | all | all | all |

**Flips.** The HAL's pointer took 16 and 32 bits a pixel only, and so did the 16-bit side's keeping of
what it covers, while the pointer calls leave a flipping program's pages alone (5). So only a
program that paused had a pointer. Both take 8 bits now, black 0 and white FFh as the DIB Engine
has them; a palette that gives those entries other colours changes the pointer's.
On the HD 5450 every fault column is 0 at both depths too, and no release test verdict changed on
either PC. By reading this was so on every card with 256 colours and a flip chain where the HAL
draws the pointer, not only on the new ones.

**No flips.** A program that puts its picture over the page on screen, unclipped, wipes the pointer
out, and nothing draws it again until the mouse moves. That is so at both depths and
is no part of the fix. On M-VEYK4N, `07b61abbe`, every fault column for flips is 0 at both depths, and
Anno 1602 still flickers: so it does not flip. That fault has
[its own record](2026-12-31-software-pointer-lost-or-copied-by-directdraw.md).

## Next


- FS98 on the fixes.
