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

## 2026-12-17: the capped watermark did not help

The owner, on `40b3afbf` and on 1.9.0 (`911e582a`), the same day: Unreal
Tournament at 640x480 "still having the same issues but bumping it to
800x600 solves the problem"; Might and Magic 8 still a blank screen with
sound ([files](../probe/issue-56-915gv-2026-12-17/), read 2026-12-20):

- `40b3afbf`, Unreal Tournament at 640x480: watermark 20
  (`Wm0Want=011D0114`), 4,612 flips, all taken, and **`PipestatAOr=
  80000203`: pipe A's FIFO underran** (bit 31). The run before the cap,
  at 22, showed no underrun.
- 1.9.0, Unreal Tournament at 800x600 (pitch 1600), the mode that
  works: watermark 20, 14,040 flips, no underrun.

So the cap is not the fix. At 640x480 the picture shifted at 22 without
an underrun and at 20 with one. Both are far from the 8 the BIOS leaves
in every mode, which our 19 and 15 replaced at 800x600 and 1024x768
without harm. That the write is what breaks 640x480 is now the
hypothesis.

GitHub 75 (2026-12-19, [record](2026-12-20-github-75-915g-dxdiag-flicker.md))
is the same chip, 8086:2582, with the same 8 MiB, on a desktop that is
itself 640x480x16.

## Test: leave FW_BLC as the BIOS set it, on the 915G/GV alone

Branch `gh56-915g-bios-watermark` (from main 3ffe2c3c):
`v9x_i9xx_note_watermarks` returns before the write when
`engine.pci_device` is 2582, so the BIOS's 8 stays. The 915GM (2592,
M-8Z30ST) keeps the computed watermarks. In the HAL, not as an engine cap
from the 16-bit side: the intel-gma driver's _TEXT was 41 bytes over its
budget with the cap. Gates pass; not run on any 915G.

What would show it right: Unreal Tournament at 640x480 steady on
GitHub 56, and DxDiag clean on GitHub 75, with `WmWrites` 0. What would
show it wrong: the same faults with the BIOS's 8 in place, which puts the
cause elsewhere (the plane or pipe setup at 640x480).

## Result: fixed (2026-12-20)

The owner ran `b2f7fcf8`: "Both are working fine now". Unreal Tournament
in Direct3D at 640x480 is steady, and Might and Magic 8 shows its
picture (their screenshot, 640x480). Their snapshot
([V9XSNAP-b2f7fcf8-ut-mm8-640x480.INI](../probe/issue-56-915gv-2026-12-17/V9XSNAP-b2f7fcf8-ut-mm8-640x480.INI)):

- `WmWrites=0`: the driver wrote no watermark.
- `FwBlc=0x01080108` in every logged mode, 640x480 (`Wm2Src=0x027F01DF`)
  included: the BIOS's 8.
- `PipestatAOr=0x00000203`: no FIFO underrun (bit 31) over 43,809 flips,
  where `40b3afbf`'s 20 had one.

So on the 915G/GV our computed watermarks are what broke 640x480; the
BIOS's 8 serves every mode used here. Why 22 and 20 fail at 640x480 when
19 and 15 do not at larger modes is not explained. GitHub 75 (same chip)
has not run this build.

## The 945G too (2026-12-24)

The same reporter's desktop GMA 950 (`8086:2772`, GitHub 84) underran the
same way at 640x480 on 1.11.0, with the same BIOS value and the same 20 from
us. It now keeps the BIOS's value as well
([record](2026-12-24-github-84-945g-640x480-unsteady.md)). The reporter
confirmed it the same day: steady at 640x480, no underrun (`4761fe3c`).
