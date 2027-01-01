# The software pointer is wiped out, or copied along, by DirectDraw on the page shown

Date: 2026-12-31. Status: fixed on Radeons with DCE 4 to 11 and on the Cezanne (DCN 2.1); open on every other card.
Split off from [the pointer over flipped pages](2026-12-30-pointer-over-flipped-pages-square-and-missing.md),
which is about programs that flip.

## Reported

The owner of M-VEYK4N (Cezanne, `1002:1638`):

- **Anno 1602**, full screen, 256 colours: the pointer flickers, on `9c6a3187a` and still on
  `07b61abbe`, which puts the pointer into every page of a program that flips ("It still flickers
  on Anno 1602").
- **Lucky Luke** (Infogrames, in a window, the desktop set to 256 colours): "the mousepointer is
  repeated many times in the menu of this games", and "the contents of other windows are
  flickering". The second may be Windows' own: all windows share one palette there. Not looked into.

## Cause, by test

Where the DIB Engine draws the pointer it is part of the picture, in the frame buffer and in the
screen shadow. DirectDraw takes it out only around a Lock and around a blit through a clipper.
`deskptr.c` draws in a window in 33 ways, the pointer moving over it, and counts what is
left when the pointer has gone. GDI's ways, DIB sections (WinG's way), GetDC, Lock and clipped blits leave
nothing, also with the mouse moved by another thread meanwhile. What does, on the t630:

| A window, normal cooperative level | 8 bpp | 16 bpp |
|---|---|---|
| A copy onto the screen, no clipper | 1,184 pixels, one block | 1,180, one block |
| 64 x 64 of the screen kept in a surface and put back, no clipper | 668, all along the pointer's path | 1,200, the same |
| The same, with a clipper | 6,299, all along the path | 6,299, the same |

- **Copied along:** the surface kept holds the pointer, and putting it back puts a pointer
  there. That fits Lucky Luke's repeated pointers. That the game does this was not seen.
- **Wiped out:** in full screen a picture copied or written over the page shown takes the pointer
  with it, and nothing draws it until the mouse moves (`ptrd.c`: no pointer in any read, six ways, both
  depths, t630 and M-VEYK4N). That fits Anno 1602, now that flips are ruled out by the fix.
- The block is the DIB Engine's save from under the pointer, put back over the new picture.

A card with a hardware pointer has neither fault. Two rows of the test are its own mistakes and say
nothing: the masked sprite, and ScrollDC at 16 bpp.

## Ways to fix it

1. **Around each blit** that reads or writes the page shown where the pointer is, have the pointer taken
   out before and drawn after, as DirectDraw does through a clipper. Needs a way from the HAL's
   Blt into the 16-bit driver, which was not looked for.
2. **A hardware pointer** on the cards that show 256 colours this way. The display engines have one.
   It ends this record and the one on flips for the card it is done on, and for no other.
3. **The driver draws the pointer itself**, onto the frame buffer only, so that the shadow never
   holds it. For every card with the shadow, and the largest change.

Files: [`../probe/software-pointer-2026-12-31/`](../probe/software-pointer-2026-12-31/).

## 2027-01-01: fixed on Radeons with DCE 4 to 11, by the second way

The HP t630 and the HD 5450 now show the pointer with the display engine
([record](../decisions/2027-01-01-dce-hardware-cursor.md)). On the t630 it is there in every sample while a
program flips, copies or writes onto the page shown, at 8 and 16 bpp, and nothing of it is left in the
picture by any of the 33 ways above. On the HD 5450 two photographs show it.

Open: the Cezanne, whose owner reported both games. Its display engine (DCN 2.1) has other
registers, and nothing has been tried on it. Every other card where the DIB Engine draws the pointer
keeps both faults.

## 2027-01-01: the Cezanne's display engine can do it too, by hand

`DCNCUR` and `DCNCUR2` on M-VEYK4N, the driver not changed, every register put back:

- **32 bpp: equal to GDI's drawing** in the middle and cut off at all four edges, by Linux's sequence as it
  is (`hubp2_cursor_set_attributes`, `dpp2_set_cursor_attributes`), image lines of 64 pixels.
- **256 colours: the pointer's colours go through the palette table**, a byte a channel. A pixel of value
  `i i i` shows index `i` up to 64h at least; 80h shows 81h, C8h C9h, F9h FAh, and FFh runs off the
  table's end and shows black. That fits a value read as `i / 255` in a table stepped in 256ths. So the image
  has to hold palette indices, scaled by 255/256 or one less in the upper half. Neither was tried.
- **Inverting is wrong in both depths**, and that may be the test's doing: it cleared
  `CUR0_PIX_INV_MODE` (`CNVC_CUR0_CONTROL` bit 2), which the BIOS has set and Linux leaves alone.

The run with that bit kept and the values corrected (`DCNCUR3`, `DCNCUR4`, same day): **256 colours equal GDI's
drawing** at 640x480 and 320x240, three places each, by either correction. Inverting at 32 bpp is
right: greys 00h, 40h, C0h, FFh show FFh, BFh, 3Fh, 00h. **In 256 colours it is not**: the palette entry
is inverted, one too far. Over entry 0 the pointer is black, over entry 7 it is F9h, red.

**In the driver since later that day.** `dce_cursor16.c` has DCN 2.1's registers
beside DCE's; in 256 colours the image holds palette entries, one less from 80h on. The bit is kept. A
shape that inverts, as the text pointer does, stays with the DIB Engine in 256 colours. The t630, which shares the file, is as
before: `PTRSUM` 77 of 77 at 32 and 16 bpp, 58 at 800x600x8, no release check verdict changed.

**On M-VEYK4N since boot 407** (`c3f73f3c4`):

| Test | Result |
|---|---|
| `PTRSUMC`, 640x480x8 | 77 of 77 places equal GDI's drawing |
| `PTRSUMC`, 1024x768x32 | 63 of 77; the other 14 are shapes that invert, over a pattern with 80h in it, which the chip inverts to a neighbouring shade |
| `PTRCC`, 640x480x8, flips of 2 and 3 pages, copies from video and system memory, writes through Lock | 42,230 samples, each with the pointer as it stands still |

Its owner, the same day: "Yeesssssssss fixed. Anno works perfectly", and of Lucky Luke and other Infogrames
games "The menu bug in 256colors is also fixed". Other windows, the Explorer's for one, still flicker while
such a game runs in a window; the owner needs no fix. Probably Windows' one palette for all; not looked into.

Still open for every card where the DIB Engine draws the pointer.
