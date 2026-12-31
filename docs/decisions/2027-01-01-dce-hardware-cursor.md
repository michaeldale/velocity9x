# Radeons with DCE 4 to 11 show the Windows pointer with the display engine

Date: 2026-12-31 and 2027-01-01. Machines: HP t630 (GX-420GI, Carrizo, DCE 11, `1002:9874`) and
W9QI0DAD (HD 5450, Cedar, DCE 5 class, `1002:68F9`). Status: in the driver, default, on branch
`eight-bit-modes`; not run on any other card.

## Why

Where the DIB Engine draws the pointer it is part of the picture. A program that copies onto the page
shown wipes it out, and one that keeps a piece of the screen and puts it back carries it along
([issue](../issues/2026-12-31-software-pointer-lost-or-copied-by-directdraw.md)). A pointer the
display engine lays over the picture has neither fault.

## What the hardware does, measured

- `CUR_CONTROL` (6998h) mode 1: bit 31 of a pixel is the AND mask's bit, the colour is the XOR
  image's. That is Windows' own rule, so shapes that invert need no special case (`HWCUR`, photos of the HD
  5450's output).
- **On DCE 11 the image's lines are 128 pixels long whatever `CUR_SIZE` says.** With lines of 64 every row
  after the first was in the wrong place: a dot at row 10 of the image was shown at row 5 (`PTRSCAN`,
  t630). DCE 5 has lines of 64 (HD 5450: image read back from memory, and photographed). DCE 8 is set to 128 by
  Linux's `CIK_CURSOR_WIDTH` and is **not measured**.
- The pointer is laid over the picture before the scaler: the scaled sizes 320x200 and 320x240 place
  it exactly.

Killed on the way, all explanations for sums that did not match before the line length was found: the
bits the BIOS leaves in `CUR_CONTROL`, the colour table's two bits below eight, and rounding after the
pointer is blended.

## What was built

- `dce_cursor.c`: image and position, pure, host-tested. `dce_cursor16.c`: the registers, in LEAFCODE.
- `shadow16.c` asks it first with each shape. If it takes the shape, the DIB Engine and the HAL are
  told there is no pointer; otherwise they draw it as before.
- The mouse interrupt writes two registers under the pointer's own update lock, with every register kept.
- The image sits behind the screen, on 32 KiB in front of DirectDraw's heap.
- The software pointer stays where a second controller is on, where the first is off, and for shapes
  other than 1, 16 or 32 bits a pixel.

## Results

`PTRSUM`, t630: 11 pointers at 7 places each, the display's checksum with the pointer against the same
shape drawn into the picture by `DrawIcon`.

| Desktop | Equal | Different |
|---|---|---|
| 1024x768x32 | 77 of 77 | none |
| 1024x768x16 | 77 of 77 | none |
| 800x600x8 | 58 | 17 inverting shapes, 2 with nothing to show there |
| 640x480x8 | 56 | 21 inverting shapes |
| 640x400x8 | 59 | 17 inverting shapes, 1 with nothing to show there |
| 320x240x8 | 57 | 20 inverting shapes |
| 320x200x8 | 55 | 20 inverting shapes, 2 with nothing to show there |

In 256 colours a shape that inverts looks different from before: Windows inverts the palette index, the
display engine the colour shown.

`PTRC`, t630, 640x480 at 8 and 16 bpp: a program flips two or three pages, or copies a picture onto the page
shown from video memory or system memory, or writes it through Lock, with the pointer at three places. Every
sample of the checksum equals the one for a still pointer; none is without it.

HD 5450: its checksum register read 0 throughout, so **the same programs' counts say nothing there**. Two
photographs, one while flipping three pages and one while copying at 1024x768x16, both show the
pointer whole. `DESKPTR` (33 ways of drawing in a window) leaves no pointer in the picture on either PC,
apart from its known-bad masked sprite row.

A move costs about 35 us on the t630 and 13 us on the HD 5450, the whole `SetCursorPos` call.
Release checks: no verdict changed against 1.14.0 on either PC. `run-checks` passed.

## Not done

- No game was run for this. No DOS box was opened, and no second monitor was connected.
- HD 6000 to HD 8000 cards other than these two, Mullins in particular, are unmeasured.
- Agent screenshots no longer show the pointer on these cards, and `V9XCURSQ`, which looks for it in
  the frame buffer, will call it hidden. Expected from the design; `V9XCURSQ` was not run.
- 32 bytes are left of the ati package's 16-bit `_TEXT`.

Files: [`../probe/dce-hardware-cursor-2027-01-01/`](../probe/dce-hardware-cursor-2027-01-01/).
