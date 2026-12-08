# FS98 full screen: the pointer leaves a trail of arrows over the cockpit (HD 7570, 1.4.1)

Date: 2026-12-09. Status: **open**. The flipped-page cursor now puts
back what it covers, and V9XCURSQ reads clean on the owner's card, but
the owner ran FS98 on that build and the trail is still there (see the
end). The fix below removed one cause, not the one FS98 shows.

Machine: M-P2BQPT, Roman's W9QI69A1, Radeon HD 7570 (Turks) fitted on
2026-12-08 in place of the Ivy Bridge HD 4000, released 1.4.1 `ati`
package installed by the owner, desktop 1280x960.

## What was reported

In `FS98_Issues_HD7570.doc` on the owner's desktop (2026-12-08): in FS98
full screen (Alt+Enter), with and without hardware acceleration, the
mouse pointer leaves a trail on the cockpit dash but not over the sky.
With the menu up (Alt) it trails over the sky too. Windowed is clean. The
HD 4000 (`intel-gma`) did not do this. The document's screenshot, a
1280x960 24-bit DIB, shows rows of white arrows across the dash; its rows
come out shuffled when read straight from the file, because Word stores
the picture in 512-byte sectors that were not put back in order
(`../probe/fs98-flip-cursor-trail-turks-2026-12-09/before-1.4.1/roman-fs98-shot-rows-shuffled.png`).

## Cause

The HAL draws GDI's cursor into each page a full-screen program flips on
screen (`flip_cursor.h`, commit 42362b05, 2026-12-01, for Age of
Mythology on the 9500 GT). It put nothing back, on the stated reasoning
that a program that flips redraws its whole page. FS98 does not redraw
its cockpit under the pointer, so each frame's arrow stayed in the page.
The sky is redrawn every frame, which wipes it there. With the menu up
FS98 stops redrawing the sky as well. `flip_cursor.c` is built into
`ati`, `nvidia` and `vbe` only, which fits the HD 4000 never showing it.

## Hypotheses the evidence killed

- **The screen shadow's read-back at the end of a cursor exclusion**
  (`shadow16.c`). First suspect from the code: the shadow lifts the
  cursor in its own copy only, then reads the frame buffer back with the
  arrow still on it. The probe's shadow log for the still Lock case
  (below) shows no cursor exclusion at all in exclusive mode:
  DirectDraw brackets nothing there, so that path never runs.
- **The DIB Engine's stale save-under.** The Lock still case leaves black
  blocks behind the cursor (the DIB Engine puts back a background saved
  before the program drew). Those are the known effect from the B6 work
  ([record](../decisions/2026-11-25-1.0-b6-oland-cursor-square.md)), black,
  not arrows, and present on any driver without a hardware cursor.

## The probe

V9XCURSQ gained two cases at 640x480x16, run after the four old ones.
Each fills for 16 frames, then stops while the cursor keeps moving on its
circle:

- `Case640Still`: a lone primary, locked each frame and a row written;
- `Case640StillFlip`: a flip chain, flipped each frame.

A case reads TRAIL when white pixels lie outside the cursor's last 32x32
cell (2-pixel margin). White only, so the DIB Engine's black blocks do
not count. The result is FAIL on a SQUARE or a TRAIL (exit 3 for TRAIL).
The first still case filled once and was 97 % overwritten by the
window's repaint after the mode change; hence the 16 settling frames.

On 1.4.1 (boot 52), probe build `9981aad1-dirty`:

| Case | Front | Other buffer |
|---|---|---|
| Case640Still | CURSOR, Trail 0 | - |
| Case640StillFlip | CURSOR, **Trail 144** in 313,234-333,266 | Trail 0 |

Case320Flip still reads SQUARE, the known 320x240 issue left for 1.1
([issue](2026-11-13-evergreen-cursor-square-over-fullscreen-game.md)).

## Fix

`v9x_flip_cursor_draw_saving` keeps the cursor's 32x32 cell (clipped)
before drawing, with the page's geometry, and reads the position once
for both. `v9x_flip_cursor_restore` puts it back, refusing a page of
another geometry (a mode change since). Host tests
(`tests/host/test_flip_cursor.c`, `test_draw_saving`) were written first
and failed to link before the code existed. The HAL (`ddhal_core.c`)
puts the kept cell back at the next flip before drawing into the new
page, and at FlipToGDISurface; it forgets it without writing at
SetExclusiveMode and when that page's surface is destroyed. The restore
is a CPU write before Flip returns, so it lands before any later draw by
the program into that page. A program that draws into the page on
screen and whose drawing falls under the cursor gets that patch put back
to the older pixels when the page goes; not seen, not measured.

GDI's page, at offset 0, is drawn as before, with nothing kept: the DIB
Engine saves and restores the cursor's rectangle there itself through the
screen shadow. The first fix build kept and restored that page too
(boot 53): the other page came clean (one arrow), but GDI's page grew
three arrows, Trail 82, where 1.4.1 had none; a restore of ours put back
pixels from under the DIB Engine's own save. The same run read 11 trail
pixels on the clean page that were the arrow at the loop's last flip, not
at the probe's last cursor position: the HAL draws only at a flip. The
probe now flips each page once more before reading.

## Measured after the fix

Second fix build `9981aad1-dirty` (the tree's id; the gate ran on the
working tree), installed by `run-release-checks.ps1 -Machine
turks7570p2`: boot 54, 8 of 8 files hash-checked. V9XD32 (default and
`/bpp16`), V9XGLP, V9XGLIDP, V9XWPRS and V9XFBCMP pass; V9XR3DP complete.
V9XCURSQ:

| Case | 1.4.1 (boot 52) | Fix (boot 54) |
|---|---|---|
| Case640StillFlip, front | Trail 144, 313,234-333,266 | **NO-TRAIL**, 105 pixels: one arrow at 332,240 |
| Case640StillFlip, other (GDI's page) | Trail 0, 1,594 near | **NO-TRAIL**, 1,594 near |
| Case640Still | NO-TRAIL | NO-TRAIL |
| Case640Flip, Case640Blit | CURSOR | CURSOR, unchanged |
| Case320Flip | SQUARE | SQUARE (the known 320x240 issue) |

The 1.4.1 run used the probe before its two extra flips; 1.4.1 was not
reinstalled to repeat it (two more restarts of the owner's machine for a
baseline that already shows a trail of several arrows). Not measured:
FS98 itself (asked of the owner, 2026-12-09), the Alt-menu case
(FlipToGDISurface), and any other family with the flipped-page cursor
(`nvidia`, `vbe`, other `ati` rows); the code is shared, so it applies to
them all.

## FS98 on the fixed build: still trails

The owner ran FS98 on boot 54 (chat, 2026-12-08 22:18 UTC): the trail is
on the dash in plain full screen and over the sky with the menu up, as
on 1.4.1. His second screenshot (in the same `.doc`, 1280x960, menu up,
taken with Print Screen, so it is GDI's view: the sky reads black there
though it shows on the monitor) is not a row of arrows but a smear: white
striped arrow shapes and fragments of the city and of red panel text
dragged along the pointer's path over the sky
(`../probe/fs98-flip-cursor-trail-turks-2026-12-09/fs98-boot54/owner-fs98-menu-up.png`).

Moved content means stale pixels written back, which is what the DIB
Engine's own cursor does when it restores its save-under over pixels the
program has since redrawn. While exclusive mode is held that save-under
is read from the frame buffer (B6), so it can also hold an arrow the HAL
drew into GDI's page at a flip, and then write it back. Step 1 of the
[plan](../plans/pointer-over-flipped-games.md), stopping the DIB
Engine's own copy while the HAL draws the cursor, was never done. Not yet
measured: this is the next suspect, not a finding. V9XCURSQ's still
cases did not catch it; it reads GDI's page clean.

## FS98 measured on the owner's card (boots 54 and 55)

FS98 was started by the agent (full screen as configured, 1280x960 on a
32 bpp desktop) and the pointer moved with `v9xctl input`.

- **Reproduced.** A slow sweep over the dash on boot 54 left stale
  arrows on it, and an arrow with an hourglass where the pointer sat
  while FS98 loaded (`fs98-boot54/agent-shot-after-sweep.png`).
- **FS98 does not flip.** V9XTRACE on boot 55, FS98 the only process:
  `CountSetExclusiveMode=1`, `FlipHandled=0`, `LockKindPrimary=0`,
  21,271 blits, D3D target at 0x258000 (the page after the primary).
  It renders off screen and blits to the primary. The HAL's flipped-page
  cursor, which the fix above changed, never runs in FS98. The fix was
  measured against a case FS98 does not produce.
- **Exclusive mode is held** (`ShadowHold=1`, V9XCURSQ `/watch`, a new
  mode that polls the shadow's event log for six seconds). DirectDraw
  brackets each blit of the 3D view with a cursor exclusion
  (`begin 0008 0,0,1280,527`), and FS98 draws parts of the panel with GDI
  while it holds exclusive mode (`begin 0009 199,512..541`).
- **The pointer's moves did not reach the shadow's MoveCursor hook**
  while FS98 ran: no `cursor` event in six seconds of moves, and the
  cursor rectangle the shadow copies stayed at 680,240. On the plain
  desktop the same moves log one `cursor` event each. Unexplained.
- The agent's screenshot is GDI's view (the shadow) while exclusive mode
  is held: black sky, a stale 640-wide copy of the scene top left, and
  stale arrows on the panel (`fs98-boot55/agent-shot-gdi-view.png`),
  matching the owner's Print Screen.

What this leaves: the trail is in the DIB Engine's software cursor while
exclusive mode is held and the shadow is not kept in step, not in the
HAL's flip path. Which write puts the stale cell on the monitor, and why
the moves bypass the hook, are not measured yet. During the `/watch`
runs FS98 presented about once a second (it may pause when another
program starts), so those logs are of a slowed FS98.

Evidence: [`../probe/fs98-flip-cursor-trail-turks-2026-12-09/`](../probe/fs98-flip-cursor-trail-turks-2026-12-09/)
(`before-1.4.1`, `after-fix` the first build, `after-fix-2` the second,
`release` and `release-2` the release-check runs with their generated
summaries).
