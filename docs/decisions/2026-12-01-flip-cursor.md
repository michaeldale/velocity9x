# The Windows cursor drawn into flipped pages

Date: 2026-12-01. Status: built for the three families with the screen
shadow (`nvidia`, `ati`, `vbe`); measured on one machine, M-KCC008
(GeForce 9500 GT G96 `10DE:0640`), on `37ab3647-dirty`. Evidence:
`../probe/flip-cursor-2026-12-01/`. Plan:
[pointer-over-flipped-games](../plans/pointer-over-flipped-games.md),
option B. Issue:
[g96-aom-pointer-missing](../issues/2026-12-01-g96-aom-pointer-missing.md).

## What it does

Without a hardware cursor the DIB Engine draws GDI's cursor into GDI's
buffer. A full-screen program that flips its own pages and leaves the
Windows cursor on (Age of Mythology with `win32Cursor=1`) shows it in
none of them.

The 16-bit driver now keeps the cursor's shape and position in the
DirectDraw shared block (`velocity9x\flip_cursor.h`), from the cursor
thunks in `shadow16.c`. A seqlock serial is odd while it is written. The
HAL draws it into each page as that page is flipped on screen
(`ddhal_core.c`), only while a program holds the display exclusively and
GDI's own page is not the one shown. Monochrome shapes and colour ones at
16 and 32 bits a pixel are taken, up to 32x32. A colour shape is drawn
only on pages of its own pixel size. The capture and the drawing are pure
C with host tests (`tests\host\test_flip_cursor.c`).

The background under the cursor is not restored. On NV50 a draw does not
wait for a flip, so the HAL cannot know when a page it drew into is
reused. The program redraws its pages every frame, which removes the
cursor.

## Measured on M-KCC008

**Mono, V9XCURSQ** (`V9XCURSQ.INI`):
- Case640Flip reads CURSOR in both the front and the other buffer,
  105 pixels each, nothing far from the cursor.
- Case640Blit is CLEAN, as before.
- Result PASS: no square.
- Both 320x240 cases have about 11,200 pixels far from the cursor. The
  blit case does too, and it never reaches the flip path, so this change
  did not cause them. There is no G96 run from before this work to
  compare with. Not explained.

**Colour, Age of Mythology at 1024x768x16, `win32Cursor=1`:**
- The pointer, parked at (512,384) over Multiplayer, is in all six
  V9XTRACE grabs (`aom-win32cursor-1-fixed-grabs-zoom.png`). Before the
  capture fix it was in none (`aom-win32cursor-1-before-capture-fix-zoom.png`).
- It is grey, where AoM's Direct3D pointer is tan
  (`aom-pointer-vs-d3d-pointer.png`). That is AoM's art, not a format
  error. `textures\cursors\cursor_pointer.cur` is a 32x32 8-bit cursor
  whose palette is greys (B6B3B4, 646062, ...). The tan arrow is the
  game's Direct3D sprite. Same outline.

**Release probes** (`g96-release-probes.md`):
- V9XGLP, V9XGLIDP, V9XR3DP, V9XWPRS and V9XFBCMP pass.
- V9XD32 fails at both depths on its one known failing case
  (Failures=0x00000001), as on 1.2.0.

## What the evidence killed

1. **"AoM's colour shape is set before the mode change and lost
   because the block is attached only between Enable and Disable."**
   The block is now attached for its whole life (`dd16.c`). AoM still
   showed no pointer (`aom-win32cursor-1-before-capture-fix-zoom.png`).
   The change stays because it is still right on its own terms, but it
   was not this bug.
2. **"`widthBytes` is the colour image's row length."** I had read
   CURSORSHAPE that way. `V9XCURSQ /peek`, with counters added to the
   block, settled it:
   - On the desktop: 168 shapes, 28 none, 0 refused.
   - Inside AoM: 1 refused. Its header was hot (0,0), 32x32,
     `widthBytes` 4, 1 plane, 16 bits a pixel.

   A 32-pixel row at 16 bits is 64 bytes, so `widthBytes` is the
   monochrome AND row, for a colour shape too. The image rows are the
   width at the pixel size, padded to a word. The capture refused every
   colour shape that was wider than 2 pixels. After the fix, AoM's peek
   reads Shown=1, BitsPixel=16, Refused=0, 952 non-zero colour bytes.
   The host test with AoM's header failed under the old rule (watched)
   and passes now.

## A trap found on the way

The struct first grew by an odd number of 16-bit words, to 4,390 bytes.
The 32-bit compiler pads it to 4,392 and the 16-bit one does not. The
shared block's `dwSize` then disagrees between the halves, and DirectDraw
gets no HAL at all: V9XD32 read NO-HAL-AT-DEPTH at both depths, and
V9XGLIDP and V9XR3DP failed (`g96-release-probes-odd-struct-no-hal.md`,
boot 34). A pad word and an exact-size assert in `flip_cursor.h` (4,392,
checked by both compilers) close it.

## Not covered

- **3dfx, s3, matrox, sis and intel-gma** do not build `shadow16.c`, so
  nothing captures the cursor there. The HAL hook is shared, but it reads
  an empty block. Gen3's hardware cursor never needed this.
- **Only one machine and one game** were measured. Nothing at 32 bpp,
  with a colour cursor, has been seen on screen.
- **The colour tests were written after the colour capture.** Except for
  AoM's header, they were not seen failing first.
- **M-KCC008's desktop is 1024x768x16**, both current and saved. Its
  machine-list entry says 32 bpp. It was left as found.
