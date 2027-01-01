# Cezanne: GTA San Andreas quits at its start when its resolution is the desktop's

Date: 2027-01-01. Status: fixed in `8492fa2a5`, measured in the game on M-VEYK4N, a
Ryzen 9 5900HX, `1002:1638`, desktop 1024x768x16.
Its owner has played it since: "looks good", "Everything is working".

## Reported

The owner, minutes after `ae7dc24f5` went in over `07b61abbe`: "GTA San Andreas doesn't start", and that
everything had worked the day before. Deleting the game's settings file (`gta_sa.set`) cured it.

## Measured, the game started by the agent, 11 to 14 s each

The settings file holds the resolution as a number, 16 (1024x768x32) in the old file and 15 (800x600x32) in the
new one. That number alone decides; the rest of the old file is harmless.

| Driver | Desktop | Game | |
|---|---|---|---|
| `ae7dc24f5` | 1024x768x16 | 640x480, 800x600, 1280x1024 | runs |
| `ae7dc24f5` | 1024x768x16 | 1024x768 | **quits** |
| test build | 800x600x16 | 1024x768 | runs |
| test build | 800x600x16 | 800x600 | **quits** |
| test build | 1024x768x32 | 1024x768 | **quits** |
| `07b61abbe` | 1024x768x16 | 1024x768 | **quits** |
| `07b61abbe` | 800x600x16 | 800x600 | **quits** |
| `68abe683a` | 1280x1024x16 | 1024x768 | runs |

So it quits exactly when its width and height are the desktop's, whatever the depth, and **the driver of the
day before does the same**. Why the owner did not meet it then is not known.

## Killed

- The longer mode list, the user clip planes, the copy of the locked screen: a test build (`c1b664ce1`,
  `gtatest.py`) switched each off by a file; it quits with all three off. The first version of this record
  suspected them.
- Direct3D 9 refusing the mode: `D9DEV` makes the same full screen device at all four sizes on this PC and on
  the HD 5450, with a second depth buffer, Present and Reset.

## What the failing start does

Flip chain, depth buffer, Direct3D context, a few batches, then a second depth buffer of the screen's size, and
everything is taken down. A good start makes its effects texture there instead (2048x1024 at 1024x768). No
request is refused. The fault Windows shows (`KERNEL32` at `bff8ac13`) comes later, in the game's own clean-up.

## Cause

V9XD9TR, the call-writing `D3D9.DLL`, in the game's folder for three starts and off again: **no call fails**. A bad and a
good start are the same for 262 lines. Then the bad one makes a depth buffer of its own, which the game does when its
window is not the size of the screen, and it quits without another call.

`D9WIN` shows the window on the HD 5450, without the game. Direct3D 9 lays a window with a title bar over the desktop
and sets the mode; the frame style stays on.

| Mode, from a 1024x768 desktop | Window | Its inside |
|---|---|---|
| 640x480, 800x600, 1280x1024 | the whole screen | the whole screen |
| 1024x768 | the whole screen | **1016x741** |

At every other size Windows resizes the window in the mode set and makes its inside the whole screen. At the same
size there is nothing to resize. From an 800x600 desktop it is 800x600 that goes wrong. A window without a
frame is right at every size.

So it lies between Direct3D 9 and Windows 98 and not in this driver, by what the window is sent and when. No
other vendor's driver was tried, so that is an inference.

## Fix

At the end of the context's creation the HAL looks at the calling thread's active window
(`src\display32\ddhal_window.c`, the decision in `src\common\window_fit.c`). If a Direct3D 9 program holds the full
screen, and its window is the whole screen with a smaller inside, the HAL takes the frame style off, asks Windows for the
inside, and puts the style back. That is the state every other size ends in.

The first attempt (`5348343b5`) assumed Direct3D 9 had taken the style off itself. It had not, and nothing
changed.

## Measured with `8492fa2a5`

- `D9WIN` on the HD 5450 (1024x768 and 800x600 desktops) and the t630 (1024x768x32): the inside is the whole screen
  at every size the PC has.
- The game on M-VEYK4N, 15 s each: 1024x768 runs from the 1024x768 desktop at 16 and 32 bpp, and with the owner's
  first settings file. 800x600 runs as before.
- Release checks: no verdict changed on the HD 5450 and the t630. `run-checks` passed.

Not tried: Alt+Tab, any other game, and programs on Direct3D 8 or older, which the fix leaves
alone.

Files: [`../probe/cezanne-gta-sa-quits-2027-01-01/`](../probe/cezanne-gta-sa-quits-2027-01-01/).
