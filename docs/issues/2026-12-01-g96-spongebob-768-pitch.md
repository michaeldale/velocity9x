# GeForce 9500 GT: SpongeBob draws five striped copies across the screen

Date: 2026-12-01. Status: fixed on 2026-12-02 and measured on M-KCC008
(one game frame and V9XDDP), not yet released. The fault was ours: a
flip chain's back buffer got a 768-byte pitch against the screen's 640.

Machine: M-KCC008 (Avon1, GitHub issue 30), GeForce 9500 GT G96
`10DE:0640`, `nvidia` package. Game: SpongeBob SquarePants: Operation
Krabby Patty
(`C:\Program Files\THQ\SpongeBob SquarePants\Operation Krabby Patty\SpongeBob.exe`).
It works on the HD 2500 in the same PC, by the owner's report. Evidence:
`../probe/g96-spongebob-2026-12-01/`.

## Reported

The owner's photo of the monitor (`owner-monitor-photo-small.png`)
shows the picture five times across, each copy full height, the whole
screen striped horizontally.

## Measured

`sponge-run.ps1`, V9XTRACE snapshot (`V9XSNA.INI`):

- The game sets 640x480 at 8 bpp, pitch 640 (ModeBpp, ModePitch, and the
  agent's `display` verb).
- It flips two pages, at 0 and 0x4B000 (640 x 480 apart).
- It creates no Direct3D context. Each frame it locks the back buffer,
  writes with the CPU, unlocks and flips (the call ring).

**The grab.** The frame grab now handles 8 bpp, writing each palette
index as grey. Grabs of flipped pages show the same five striped copies
as the photo (`grab0-as-shown-640-pitch.png`). So the bytes in video
memory are laid out wrong; the scanout is not at fault.

**Where the period is.** An autocorrelation of the grab's bytes has its
strongest period at 768 bytes (mean difference 15.2, against 25.9 or
more everywhere else except 1). Read back at a 768-byte pitch, the same
bytes are a clean SpongeBob scene (`grab0-read-at-768-pitch.png`). The
game writes its rows 768 bytes apart into pages that are 640 bytes a
row.

**What it is not.** Read as 640x240x16, 320x480x16 or 320x240x32, the
bytes still show five copies, so it is not a depth mismatch.

## Cause

V9XDDP `/pal8` now builds a flip chain in each 8 bpp mode and records
the back buffer's pitch (`V9XDDP-pal8-before-fix.INI`):

| Mode | Primary pitch | Back buffer pitch (GetSurfaceDesc and Lock) |
|------|---------------|----------------------------------------------|
| 640x480x8 | 640 | 768 |
| 640x400x8 | 640 | 768 |
| 320x240x8 | 320 | 512 |
| 320x200x8 | 320 | 512 |

The nvidia engine asks DirectDraw for surfaces on 256 bytes
(`dwOffscreenAlign`, `eng_nv50.c` `V9X_NV50_SURFACE_ALIGN`), and
DirectDraw rounds the back buffer's row up to that. The HAL already
gives a chain's back buffers the display pitch when the two differ
(`v9x_request_back_buffer_blocks`, ddhal_core.c). But it compared the
display pitch with the packed row rounded to 8, not to the engine's
alignment, so it saw 640 against 640 and left the buffer alone. At 16
and 32 bpp the rows (1280, 2560 and up) are already multiples of 256,
which is why only 8 bpp broke. Whenever SpongeBob flipped, a page
written at 768 was scanned at 640.

The fix rounds the packed row to `dwOffscreenAlign` before comparing.
It is in the shared HAL, so any engine with an alignment above 8 is
covered.

## Fixed (2026-12-02, M-KCC008)

- V9XDDP `/pal8`: the back buffer's pitch equals the primary's in all
  four modes: 640, 640, 320, 320 (`V9XDDP-pal8-after-fix.INI`).
- SpongeBob: the grabbed flipped page is one clean scene
  (`grab0-fixed.png`).
- Release probes: unchanged from before the fix, 5 of 7 exit 0, with
  V9XD32's one known failure (`g96-release-probes-after-fix.md`).

The owner has not yet seen it on screen.

## What the evidence killed

**Hypothesis:** the 9500 GT's VBIOS lists a 768x480x8 mode (VBE 0x162,
pitch 768), the driver publishes it to DirectDraw
(`V9XMODES-boot10.INI`, Row0a), and the game took its pitch from it.

**Test:** a build that left 768x480 out of DirectDraw's list (V9XDDP
`/pal8` confirmed it was gone).

**Result:** SpongeBob still wrote 768-byte rows, five copies
(`grab0-768x480-hidden-still-broken.png`). The mode was a coincidence of
the number, and the build was never committed.
