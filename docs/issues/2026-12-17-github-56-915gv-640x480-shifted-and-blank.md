# 915GV (GitHub 56): games at 640x480 shift sideways or go blank

Filed 2026-12-17. The ESPRIMO C5900, Intel 915GV `8086:2582`, on test build
`01297845`, the one whose flips work
([record](../decisions/2026-12-16-915gv-second-pipe-declined-every-flip.md)).
**A fix is written and has not run on this PC.**
Evidence: [the owner's files](../probe/issue-56-915gv-2026-12-16/).

## Report

- 3DMark no longer flickers. Quake 2 (OpenGL) is right.
- Unreal Tournament, Direct3D: the picture jumps sideways and wraps.
- Might and Magic 8, Direct3D: videos and menus are right, then a new game shows
  an even grey screen with the sound running. Alt+F4 leaves a black screen and
  the PC needs a reset.
- "I think it is VSynced all the time", with VSync at Always off.

## Measured

From the snapshot after Unreal Tournament:

- Flips work: 5,159 handled, none declined, no draw into the page on screen.
- Plane A is live at 640x480x16. Its share of the display FIFO is 28 entries
  (`DSPARB=1D9C`).
- The driver's watermark for that mode is 22 (`Wm3Want=011D0116`). At 800x600 it
  is 19 and at 1024x768 it is 15. The BIOS leaves 8 in every mode.
- No FIFO underrun at any flip (`PipestatAOr=00000203`).

In the photo the crosshair is drawn twice, about 125 pixels left of centre and
168 right: -249 and +337 bytes, near whole 64-byte FIFO lines. The photo is a
blend of frames, so these are rough.

There is no log of Might and Magic 8 on this build. The PC was reset.

## Suspected cause

The refill asked for at the watermark is a burst of eight entries. At 22 of 28
there is room for six. i915's formula, which this driver uses, does not guard
against that. What supports it:

- 640x480 is the only mode on this PC that overfills. 3DMark's are 19 and 15.
- Every live watermark in this project's other Gen3 captures is 20 or less, in a
  FIFO of 31.
- The watermark is only written when a program flips. The build before this one
  declined every flip, and OpenGL does not flip.

**Not shown:** that the overfill is what moves the picture, or that it explains
the grey screen. No register here reports an overflow.

## Change

`v9x_i9xx_wm_plane` keeps a live plane's watermark a burst below the top of its
FIFO: 20 for this mode, the others unchanged. The host test failed first on the
owner's values.

## VSync

Always off cannot raise the frame rate past the refresh on Gen3. The plane's base
is taken at the blank however it is written
([record](../decisions/2026-11-07-gen3-unsynced-flip-held.md)). All 5,159 flips
used the setting.

## Next

Test build `40b3afbf` was posted 2026-12-17
([comment](https://github.com/michaeldale/velocity9x/issues/56#issuecomment-7791942219)):
Unreal Tournament and Might and Magic 8 at 640x480. If
either is still wrong, run them with VSync on Game decides, then at 800x600.
