# 16 bpp modes on a card whose BIOS has none: draw in memory, convert to 32 bpp

Date: 2026-12-27

Status: **works in a VMware guest made to behave like such a card. Not run
on the RTX 3080 it was written for, or on any real card.** Phase 2 of
[the RTX 3080 plan](../plans/nvidia-ga102-rtx3080.md).

## What it does

The RTX 3080's BIOS lists 8 and 32 bpp modes only, so a game that asks for
640x480x16 gets no mode. The `vbe` package now offers a 16 bpp mode for each
32 bpp one the BIOS has, when a complete mode scan found no 16 bpp mode at
all. The card is set to the 32 bpp mode. GDI and DirectDraw draw to a 5:6:5
frame buffer in locked system memory, and whatever changes on the page being
shown is converted to the screen:

| Drawing | Converted by |
|---|---|
| GDI, the pointer | the 16-bit driver, through the screen shadow's path |
| Flip | the HAL, the whole page |
| Unlock, Blt, on the shown page | the HAL, the rectangle |

The block is 16 MiB, or less when Windows cannot give that, down to the
visible page alone. Without even that the mode is refused. It is kept after
the mode ends, because programs hold pointers into it.

`vbe` only: the other families' engines draw into the card's own memory.
The gate is the BIOS's mode list, not a device id. For testing,
`C:\V9XDIAG\CONV16.TXT` makes a card that has 16 bpp modes take this path.

## Measured

VMware Workstation 26 guest, `vbe` package, build `conv16-dirty`, marker file
present; the control is the same build without it, on the BIOS's own 16 bpp
modes. Pictures were captured from the host, since a read-back inside the
guest reads the memory and not the screen. Reports and three captures:
[conv16-vmware-2026-12-27](../probe/conv16-vmware-2026-12-27/).

| Test | Converted | Native 16 bpp |
|---|---|---|
| V9XFRNT, page 1: nine ways to draw to the shown surface, 128 ramp colours | every checked pixel exact | exact |
| V9XFRNT, page 2, after 101 flips | exact | **never shown** |
| V9XDDP, 1,743 report lines | COMPLETE, same but for addresses and times | COMPLETE |
| V9XGDI `/auto` at 800x600 | PASS | not run |
| Full-screen DOS box and back | desktop intact | not run |
| One flip, 640x480 | 0.43 ms | 0.0007 ms, nothing shown |
| 256x256 GDI fill, 1024x768 | 97 us | 47 us |
| 256x256 GDI screen copy | 109 us | 58 us |

`V9XFRNT.EXE` is new (`scripts/build-front-surface-probe.ps1`). It covers
Lock, colour fill, copies from video and system memory, colour key, GetDC,
stretch and BltFast. All of them reach our code, so DirectDraw's own
software blits do too.

The native column's missing second page is
[the known declined-flip fault](../issues/2026-12-15-declined-flips-show-every-other-frame.md),
now measured on `vbe`. Converted modes do not have it.

The times are this PC's and VMware's; the RTX 3080's are below. The
conversion writes 1.2 MB over the bus for each 640x480 flip, 3.1 MB at
1024x768.

## On the RTX 3080: it works

2026-12-27, M-Y594FB, boot 4, build `352ce2db`, no marker file: the BIOS
has no 16 bpp modes, so the driver took this path by itself
(`ScreenShadow=convert-16bpp`). Reports:
[conv16-rtx3080-2026-12-27](../probe/conv16-rtx3080-2026-12-27/).

| Test | RTX 3080 |
|---|---|
| Desktop to 1024x768x16 and back to 32 | done |
| V9XGDI `/auto` | PASS |
| V9XFRNT, 640x480x16 | DONE, no call failed |
| One flip, 640x480 | 0.83 ms (101 in 83.7 ms) |
| One flip, 800x600 | 1.30 ms (101 in 130.9 ms) |
| One flip, 1024x768 | 2.12 ms (101 in 214.6 ms) |
| One flip, 1360x768 | 2.81 ms (101 in 284.1 ms) |
| 256x256 GDI fill, 1024x768 | 197 us |
| 256x256 GDI screen copy | 191 us |

**The monitor showed both pictures right**, page 2 with its white bar after
the 101 flips: the owner's photos on
[issue 89](https://github.com/michaeldale/velocity9x/issues/89#issuecomment-8112256850),
compared by eye with the VMware captures. Exact colours cannot be judged
from a photo.

The 800x600 and 1360x768 modes, whose rows are padded, ran the same day
with a white line added down the last column: no call failed, and the
owner, watching, reported none slanted and the line present.

## The restart that hung first

2026-12-27, M-Y594FB, build `352ce2db`. The three driver files were staged
in `C:\V9XC16` with a `WININIT.INI` rename, and the PC was restarted at
01:23:48 UTC with the agent's `reboot`. It had not answered more than 15
minutes later. Nothing was tested.

It hung shutting down, with the old 1.12.0 driver: the owner found
"Windows is shutting down" on the screen and switched it off and on. The
rename then ran and the new driver started (boot 4, all three files
matching the build). The cause of the hang is not known. Use `reset` on
this PC.

The earlier install on this PC restarted it with `reset`, so this was also
its first `reboot`. The old files are kept in `C:\V9XC16` as `V9XODRV.BIN`,
`V9XOHAL.BIN` and `V9XOVXD.BIN`.

## Limits

- Flips are not timed to the monitor's refresh, so a picture may tear and a
  program that relies on flips for its speed runs unpaced.
- A program that keeps writing through a pointer from a Lock it never
  unlocks is not seen until something else is converted over it.
- Direct3D drawn straight to the shown surface, with no flip or Blt, is not
  converted.
- The pointer may leave one stale pixel if it moves inside the few
  instructions between reading and writing that pixel. Read from the code,
  not seen.
- The guest's 32 bpp modes have no padding at the end of a row. The
  RTX 3080's 800x600 and 1360x768 do, and were right there.

## Checks

Host tests (12 for the new module, failing first against a stub), the full
gate with all nine packages. `_TEXT` of the `vbe` driver is 53,995 bytes of
57,344.
