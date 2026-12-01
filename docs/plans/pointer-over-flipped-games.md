# The pointer over full-screen games that flip: NV50 hardware cursor, or the software cursor in the flip chain

Date: 2026-12-01. Status: proposed; no code.

## The problem

A full-screen game that keeps the Windows cursor and flips its own pages
loses the pointer on every package without a hardware cursor. The DIB
Engine draws the software cursor into GDI's buffer at offset 0, and the
game flips other pages. Measured on the 9500 GT in Age of Mythology: the
pointer in none of six grabbed frames
([issue](../issues/2026-12-01-g96-aom-pointer-missing.md)). The Oland
showed the same mechanism with V9XCURSQ
([record](../decisions/2026-11-25-1.0-b6-oland-cursor-square.md)).
Only Gen3 has a hardware cursor (`src/display16/cursor16.c`).

## Option A: an NV50 hardware cursor (what was asked first)

What is known, with its source:

- On G80 and later the cursor is part of the display engine. nouveau
  drives it through two channels: its image and enable as methods of the
  head on the core channel, and its position through a PIO channel, one
  per head (`nv50_disp_curs`, control and user index 7; user area
  `0x640000 + user * 0x1000`; nouveau `engine_disp_nv50.c`
  `nv50_disp_pioc_init`, `nv50_disp_chan_user`).
- The legacy NVIDIA cursor (cursor address in CR30/CR31/CR2F, position in
  the RAMDAC) is not there: envytools' MMIO map lists PRAMDAC, "RAMDAC,
  video overlay, cursor, and PLL control", for NV11:NV20 and NV25:G80
  only. On the GT218 the RIVA extended CRTC indices this driver tried
  (CR19 behind CR1F) were dead
  ([record](../decisions/2026-11-16-gt218-flips-through-vga-crtc.md)).
- This driver does not run the core channel. The VBIOS sets every mode,
  the head scans out through the VGA emulation, and flips go through the
  VGA start address (same record). nouveau takes the display from the
  VBIOS (610024h bit 8) and from then on sets modes through the core
  channel. envytools' G80 VGA emulation and PDISPLAY pages are "write me"
  stubs; nothing documents a cursor while the VGA emulation owns the
  display.

So a hardware cursor on these chips means taking over the display engine:
the core channel's push buffer in video memory, the hand-over from the
VBIOS, and every mode set through it, with the supervisor interrupts that
follow. It is the EVO project the flips work set aside, done for a
pointer. On a remote owner's machine, a fault there is a black screen.

## Option B: the software cursor in the flip chain, every family

The HAL already sees every flip. While a process holds exclusive mode and
GDI's cursor is shown, it would:

1. keep the cursor's shape and position where both halves can read them
   (the 16-bit driver's SetCursor and MoveCursor, into `V9X_DD_SHARED`),
   and stop the DIB Engine drawing its own copy into GDI's buffer for as
   long as that lasts (as `shadow_hold` already says when exclusive mode
   is held);
2. at each flip, put back what was under the cursor in the page going
   away (it becomes the game's back buffer), then save what is under it in
   the page coming on screen and draw the cursor there;
3. on a cursor move between flips, do the same in the page on screen, so
   a game at 4 frames a second (AoM's menu on this card) does not drag
   the pointer at 4 frames a second.

What it needs answered first, by probe, not assumption: how a game that
locks or blits its front buffer meets the drawn cursor; what the engine's
own pending flip means for a CPU write to the page coming on screen (the
existing flip waits); and whether DirectDraw's own cursor handling in
exclusive mode already calls the driver at points this can use. V9XCURSQ
measures the result: the pointer in every flipped page, no square, no
trail.

It covers every package at once and stays inside what this driver
already drives.

## Recommendation

B, starting with a V9XCURSQ run on the 9500 GT to fix the baseline, then
the shared cursor state and the flip-time draw on one family. A stays
open for a later EVO effort, which would also bring modes the VBE does
not offer. Until either exists, a game's own cursor setting (AoM's
`win32Cursor=0`) is the workaround.
