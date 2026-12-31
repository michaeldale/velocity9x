# FS98 full screen: the pointer leaves a trail of arrows over the cockpit (HD 7570, 1.4.1)

Date: 2026-12-09. Status: **2026-12-29: old pieces of picture in the sky with the menu open, and the trail on the panel, both reported by the owner on `41f244c96`: three faults fixed (last section). The menu's is gone in a repeatable test on the owner's card (boot 139); the panel's trail was not reproduced without the owner's hand, and their own look is owed.** Before that: **the pointer that showed over the sky only while it moved and the picture torn into stripes while the left button is held are both fixed 2026-12-28 and measured in FS98 on the owner's card (boot 134, last two sections); the owner's own look at the monitor is owed.** Before that: open again 2026-12-25: trails on 1.11.0 while a button is held or a menu is open. **fixed in source 2026-12-12 (40770afb, the busy-screen trail), all release probes pass on the owner's card (boot 76); the owner's real-mouse repeat clean at boot 76; FS98: no trail, but over the 3D sky the pointer shows only while it moves (owner, 09:07Z), open.** Earlier: reopened 2026-12-11 (still on 1.6.0); fixed in the working tree, measured by the
agent in FS98 on the owner's card (boot 59); the owner's own FS98 check
is owed.** The first fix (the flipped-page cursor's restore, below) was
real but not FS98's cause: FS98 never flips. The cause is the screen
shadow's read-back of the cursor's rectangle while exclusive mode is
held; see "The cause FS98 shows" at the end. V9XCURSQ's 320x240 SQUARE,
open since B6, reads CURSOR on the same build.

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
- ~~The pointer's moves did not reach the shadow's MoveCursor hook.~~
  Wrong: `v9xctl exec` returns before the program runs, so those moves
  landed before `/watch` began. With `/watch` writing a start marker and
  the moves waiting for it, each move logs its `cursor` event.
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

## The cause FS98 shows (boots 56 to 59)

### Tools

V9XCURSQ, run beside FS98 by the agent:

- `/dump` reads the frame buffer and the shadow through the shared
  block's flat addresses, counts panel pixels that differ, and writes a
  720x420 box of each as PPM (`/dumpsky` takes the box from the top). It
  is what the monitor shows; the agent's screenshot is GDI's view.
- `/watch` polls the shadow's event log for 15 s at time-critical
  priority and keeps the events around each SetCursor and MoveCursor in
  memory, written to `V9XCSQW.LOG` at the end. It also checksums the
  32x32 cell at 420,700 (the turn coordinator, which shows a tooltip) in
  the frame buffer and the shadow on every poll. An earlier version wrote
  its 900 lines into `V9XCURSQ.INI`; the file passed 52 KB and the next
  profile write faulted in KRNL386 (Win9x profile files stop at 64 KB),
  leaving a fault dialog and an unkillable process until a `reset`.

### What happens

FS98 holds exclusive mode (`ShadowHold=1`), renders off screen and blits
to the primary, about 450 cursor exclusions a second, each over rows
0-527; it draws its gauges and tooltips through GDI. While exclusive mode
is held the HAL does not keep the shadow in step, so shadow16.c reads the
cursor's rectangle back from the frame buffer before the DIB Engine saves
what is under the cursor (B6). The DIB Engine lifts the cursor in the
shadow only; the copy out comes at the end of the bracket, or at
CheckCursor. Any read-back in between takes the cursor still on the
frame buffer for background, the DIB Engine saves that, and the next move
puts the pointer back for good. Three paths did it, each found and
measured in turn:

1. **Exclusions** (`begin 0008`). The lift reached the frame buffer only
   at the end; the end's read-back came first. Fix: copy the lifted
   rectangle out right after the DIB Engine's deBeginAccess
   (`v9x_shadow_copy_lift_if`). Boot 57: the pointer left at 640,480 (in
   the exclusion's rows) went, the three panel spots stayed.
2. **Drawing brackets** (`begin 0009`, FS98's tooltips and gauges under
   the pointer): the same, the DIB Engine redrawing at CheckCursor. Fix:
   the outermost drawing bracket reads the cursor's rectangle back and
   copies the lift out the same way. Boot 58: one spot of three, then two
   of three, still left a pointer; three rests on bare panel (no tooltip)
   left none.
3. **A flag that outlived its nest.** The cell checksum pinned it: on
   boot 58 the cell went frame buffer != shadow at 6989 ms, in a drawing
   bracket that skipped the read-back, and the next bracket baked the
   pointer (`V9XCSQW-cell-bake.LOG`). The DIB Engine brackets an empty
   rectangle (0,0,0,0) around its own SetCursor; `v9x_shadow_drew` was set
   at its begin and cleared only at an end with something pending, so it
   stayed set into the next bracket, which then skipped both. Fix: the
   outermost end clears it whatever is pending.

### Measured

Each fix installed by `run-release-checks.ps1 -Machine turks7570p2`
(8 of 8 files hashed; V9XD32 default and `/bpp16`, V9XGLP, V9XGLIDP,
V9XWPRS and V9XFBCMP pass, V9XR3DP complete, every time). The pointer
rested 2-2.5 s at panel spots with tooltips, then left:

| Boot | Build | Pointers left behind |
|---|---|---|
| 56 | ba498be1 (no shadow change) | 4 of 4, and the start position |
| 57 | fix 1 | 3 of 3 panel spots; start position clean |
| 58 | fixes 1-2 | 1 of 3, then 2 of 3 |
| 59 | fixes 1-3 | 0 of 2 visits to 420,700, 0 of 7 tooltip rests (1.8 s each) |

Boot 59 cell checksum: `55F43982` before the first visit, the same after
both. With the menu up (Alt), seven rests over the sky left nothing
(`dump-sky-menu-up-after-sweep.png`). V9XCURSQ on boot 59, FS98 closed:
Result=PASS, the first on this card; Case320Flip reads CURSOR (684 near)
where every earlier run read SQUARE (1376 on boot 54); every other case
unchanged.

### Not settled

- Once on boot 59, with the menu up after the probe had started, the
  frame buffer above the panel held the shadow's stale picture (black,
  and FS98's 640-wide startup window), with the cursor cells along the
  pointer's path showing the real sky
  (`dump-sky-menu-up-black-once.png`). That matches the owner's menu-up
  screenshot. The next try with the menu up, logged with nothing lost,
  showed no large copy over the sky and FS98 kept drawing it. Not
  reproduced, cause unknown.
- Each move injected by the agent is followed by a one-pixel GDI bracket
  at (423, x) that copies one stale shadow pixel out: dark dots in the
  sky. Probably the agent's input path; not seen from a real mouse, not
  measured.
- Cost: two 32x32 transfers per bracket while exclusive mode is held
  (about 450 a second in FS98). Not timed.
- Other families with the shadow (vbe, the ati Evergreen, VI and CIK
  rows) run the same code; measured on Turks only.
- The owner's own check in FS98.

Evidence: [`../probe/fs98-flip-cursor-trail-turks-2026-12-09/`](../probe/fs98-flip-cursor-trail-turks-2026-12-09/)
(`before-1.4.1`, `after-fix` the first build, `after-fix-2` the second,
`release` and `release-2` the release-check runs with their generated
summaries; `fs98-boot54` to `fs98-boot59-fix3` the FS98 runs,
`release-3` to `release-5` the installs of the shadow fixes).

## The owner: still there in 1.6.0 (2026-12-11)

Remote-help chat, M-P2BQPT, 2026-12-11 22:03Z, after the 1.6.0 release
build was installed on the card that morning: the trailing pointer "is
still not resolved ... present even in v.1.6.0". Earlier the same chat
(2026-12-09 02:02-05:00Z, after the boot 59 build) the owner reported:

- artifacts still in FS98 (details in "UPDATE #2" of
  `FS98_Issues_HD7570.doc` on the owner's desktop, not read yet);
- the same trail in 3DMark 99, from the moment the splash screen appears
  in its full-screen mode until the main window opens, when the mouse
  moves; PrtScrn clears the marks, so no screenshot;
- the same 3DMark 99 trail on another of the owner's machines, a FirePro
  W4100 (not a remote-help machine here).

So the boot 59 fix did not end it on the owner's hardware, and FS98 is
not the only trigger: a program in exclusive mode before it first draws
shows it too. Status reopened. Not investigated yet.

## The owner's photo of the 3DMark 99 case (2026-12-12)

Chat, 04:11-04:13Z: a phone photo in `PointerTrail.doc` on the owner's
desktop (screenshots clear the marks), and "this does not happen on the
HD4000 / 4600 gpus". The document is WordPad's: the photo is an inline
1200x1600 24 bpp DIB, read out of the WordDocument stream with a scratch
compound-file reader (the host's Word refuses .doc by policy). Reduced
copy: [`3dmark99-splash-trail-photo.jpg`](../probe/fs98-flip-cursor-trail-turks-2026-12-09/owner-2026-12-12/3dmark99-splash-trail-photo.jpg).

- 3DMark 99 Max's splash over the teal desktop, before its main window.
  Above it, in a band about the splash's width, some 15 pointer images
  left behind: whole arrows, and thin vertical slivers that are an
  arrow's left or right edge only.
- The owner's text: moving the pointer left to right leaves the
  fragments; moving it right to left back over them erases them. The
  same happens at 3DMark 2000's splash.
- Not on the HD 4000 or HD 4600 (Intel, hardware cursor); on the HD 7570
  and the owner's FirePro W4100.

The direction dependence and the edge slivers suggest a restore that
covers the old rectangle only partly when the new one overlaps it from
one side: the stale-overlap read-back or the lift's copy-out in
`shadow16.c` (`v9x_shadow_stale_overlap`, `v9x_shadow_copy_lift_if`).
Hypothesis from the photo alone, not checked against the code or
reproduced. The cards that show it are the ones whose desktop goes
through the screen shadow.

## Not reproduced with injected moves (2026-12-12, boot 73, 1.6.0)

V9XCURSQ gained `/splash` and `/splashmouse` (start 3DMark 99 Max,
sweep the pointer left to right in five rows over and above its splash
with SetCursorPos or mouse_event, then dump frame buffer and shadow of a
720x420 box at 280,270 on the 1280x960 desktop) and `/splashlog` (the
same without moves, for the owner's real mouse, logging every shadow
event for 5 s). Evidence: [`splash-2026-12-12/`](../probe/fs98-flip-cursor-trail-turks-2026-12-09/splash-2026-12-12/).

- Three sweeps, 360 moves each: no pointer left in the frame buffer.
- Exclusive mode was not held at any sampled move (HeldMoves=0), but the
  log shows 3DMark switching to 640x480 and back at 667-769 ms
  (flush-all 640x480, then 1280x960, with held read-backs of the cursor
  in between).
- The HAL marks the splash's rectangle (430,395-850,565) stale ~2000
  times: 3DMark redraws it to the screen continuously, so the shadow is
  behind there. After the sweep the shadow holds the splash only in
  vertical strips where the cursor's read-backs passed, and one arrow
  baked in at 598,450; the frame buffer was correct.

Hypothesis (not confirmed): a real mouse moves the pointer from the
mouse interrupt, which can arrive while DirectDraw or the driver has
the screen busy (DE_BUSY). The DIB Engine then leaves the pointer drawn
where it was and lifts it later, at CheckCursor; `v9x_shadow_check_cursor`
copies only the current rectangle to the screen, so the old position's
repair stays in the shadow and the arrow stays on the frame buffer,
whole or as an edge sliver where the new rectangle overlaps it. Moving
back over it copies the repaired shadow out, which matches the owner's
"right to left erases them". SetCursorPos and mouse_event wait for the
Win16 lock that 3DMark's redraws hold, so they never land in a busy
window, which would explain why the sweeps did not reproduce it. The
owner's `/splashlog` run with the real mouse is asked for; not run yet.

## Reproduced with the real mouse, cause, fix (2026-12-12)

Evidence: [`owner-splashlog-2026-12-12/`](../probe/fs98-flip-cursor-trail-turks-2026-12-09/owner-splashlog-2026-12-12/).

- The owner's `/splashlog` run (08:16Z, 1.6.0, boot 73): the frame
  buffer above the splash holds whole arrows and edge slivers
  (`fb-real-mouse.png`); the **shadow at the same moment is clean**, its
  one pointer elsewhere (`shadow-real-mouse.png`). HeldPolls 19 (exclusive
  mode for ~19 ms, the 640x480 round trip), 21 overlap read-backs. So the
  shadow was right and the copies out missed places: not a bad read-back.
- Cause: the DIB Engine tests DE_BUSY before drawing the pointer, and
  DirectDraw sets it while it has the primary. A move then leaves the
  pointer drawn where it was; the engine lifts it later, at a free move
  or CheckCursor, in the shadow only. `shadow16.c` copied out the
  requested rectangles (old and new at a move, the current one at
  CheckCursor), never where the pointer had been left drawn.
- Fix 1, `5eab8882`: a trail (`shadow.c`) of every pointer rectangle since
  the engine last drew the pointer, copied out when it draws with the
  screen free. It broke V9XWPRS (boots 74, 75): the probe jumps the
  pointer from its window to the screen's corner, and the bounding box
  between them covered presented pixels the shadow had not read back.
- Fix 2, `40770afb`: the trail copies only after a busy deferral, and its
  exact span is read back before the engine runs. Boot 76: all seven
  release probes pass (V9XWPRS included).

Status: fixed in source and measured by the probes on the owner's card;
the owner's repeat of `/splashlog`, and FS98, are owed.

The owner's repeat (boot 76, 40770afb's set, real mouse, about 09:00Z):
the frame buffer above the splash holds only the live pointer, no arrow
or sliver (`fb-real-mouse-fixed-boot76.png`); the log shows 54 trail
copies (`copy 0004`), which the old code never made, and 24 held polls,
as before. The repro is fixed. FS98 full screen is still owed.

The owner by chat, 09:03Z: "It appears to be fixed / working", but "right
before the splash disappeared and the main window appeared, there were
one or two 'orphaned' pointers"; negligible to the owner, who would not
vouch that the HD 4000/4600 do not show the same. That moment holds
3DMark's 640x480 round trip (exclusive mode held about 20 ms, held
read-backs of the cursor in 640x480 coordinates), a different path from
the busy-screen trail fixed above. Residual, not investigated.

FS98 on 40770afb's set, the owner by chat 09:07Z: "FS98 stil has
issues. The mouse pointer on the '3d-section' (sky area) is only visible
when you move it, whereas it displays cleanly on the dashboard". No
trail reported. A video is promised (to the owner's desktop). Likely
reading, not measured: FS98 blits every frame over the pointer while it
holds the screen, and nothing draws the pointer back until it moves,
the software cursor's own limit over a full-screen blitter that never
flips (the HAL draws GDI's cursor only into flipped pages). Open.

## 2026-12-25: a trail again, on 1.11.0

The owner, in `v9x_Cards_Tested.txt` on the desktop: FS98 "still shows screen
corruption when mouse pointer moves". With the left button held, it "shows a
trail / corruption (moves the top area around)"; with a menu open it trails
without the button. The pointer alone moves cleanly. "This is not urgent."

The PC holds the 1.11.0 `ati` set today (V9XDISP.DRV `70542DE3`, V9XHAL.DLL
`642126E2`), which contains 40770afb, so this is a case that fix does not cover,
not an old driver. A video, `FS98_Pointer_Corruption.mp4` (89 MB), is on the
desktop; not fetched or watched yet. Both cases are ones where FS98 or Windows
draws a menu or drags something, which none of the probes does. Open.

## 2026-12-28: the pointer over the sky, cause and fix

Machine: M-P2BQPT, HD 7570, FS98 full screen (1024x768, 16 bpp) on the
runway, pointer resting. Builds are `10906b6e1` plus the working tree (dirty).
Evidence:
[`fs98-pointer-over-copies-turks-2026-12-28/`](../probe/fs98-pointer-over-copies-turks-2026-12-28/).
`V9XCURSQ /sample` (new) reads the frame buffer beside FS98 for 8 s and counts
the polls in which the pointer's own pixels are there.

| Driver | Over the sky | Over the dash | Copies a second (sky, dash) |
|---|---|---|---|
| before | 1 % | 100 % | 333, 339 |
| the HAL waits for the copy | 1 % (0.98) | 100 % | 317, 325 |
| and CheckCursor called at the exclusion's end | 1 % (0.86) | 100 % | 321, 327 |
| and with DE_BUSY lifted for that call | 78 %, 76 % | 100 % | 229, 268; 265, 291 |

- FS98 copies its 3D view to the screen every frame. DirectDraw puts a cursor
  exclusion around each copy, and the DIB Engine lifts the pointer for it.
- Ending an exclusion does not draw the pointer again. The DIB Engine does that
  at its next `CheckCursor`, which does nothing while DE_BUSY is set
  (`DIB_CheckCursorExt`, read from a Windows 98 DIBENG.DLL). The log shows
  DE_BUSY still set at every exclusion's end (`end 0088`). At 300 copies a
  second a check almost never got through.
- Fix: `v9x_shadow_redraw_cursor` (shadow16.c) makes that check at the
  outermost end of an exclusion, with DE_BUSY lifted for the one call.
- The part of each frame in which the pointer is still missing, about a
  quarter, is the copy itself, for which it has to be lifted. FS98 runs far
  above the monitor's rate here, so it may be seen to flicker; nobody has
  looked at the monitor yet.
- Cost, from the two runs above: 0.5 to 1.4 ms a frame.

Killed: the copy landing after the pointer was drawn. It happens (V9XCURSQ's
queued copies left the last frame's pixels under the pointer in 3 of 120
frames, none once the HAL waits, `v9x_shadow_blit_settles`), and that wait is
kept because the redraw reads those pixels, but alone it changed nothing in
FS98.

V9XCURSQ's new `Case640CopyClip` is the regression test: pointer missing in 109
of 120 frames before, 0 after. The release probes pass on the final build.

Not fixed: `Case640Copy`, the same copy without a clipper on the primary.
DirectDraw makes no exclusion there, so nothing tells the driver to draw the
pointer again, and it is missing in 120 of 120 frames. No game is known to do
this.

The shadow is shared by the `ati`, `nvidia` and `vbe` packages. Only this card
has run the change.

### The held button and the menu

Swept over the sky with the frame buffer saved after each (`fs98-after-busy/`):
plain is clean (`plain-screen.png`), and so is the pointer with the menu bar
open (`menu-screen.png`; the black band is where the drag before it had moved
the view from). With the left button held FS98 drags its view, and the top of
the screen is torn into stripes (`held-screen.png`), which is the owner's
"moves the top area around".

Likely cause, from the pictures: the stripes hold sky up to x = 640 and black
after it, which is what the shadow holds at that moment (`flying.png`, a GDI
screenshot, so a picture of the shadow), not what is on the screen. FS98's
copies reach the frame buffer only. While a program holds the screen the HAL
does not mark the shadow stale, so GDI draws the drag outline over old pixels
and they are copied out with it. Not fixed. That it is older than today's
change rests on the owner's report from 1.11.0; the sweep was not run on the
driver before it.

## 2026-12-28: the stripes while the button is held, fixed

Same machine, FS98 on the runway, the same drag as in `held-screen.png` above.
Evidence:
[`fs98-held-button-stripes-turks-2026-12-28/`](../probe/fs98-held-button-stripes-turks-2026-12-28/).

The cause above is confirmed by its fix: with the shadow's old pixels read back
first, the same drag shows only the drag outline (`fs98/held-screen.png`; three
builds, three clean pictures), and a GDI screenshot of FS98 shows the flight
rather than an old picture (`fs98-every-row/flying.png`).

- While a program holds the screen on GDI's own page, the HAL now marks what it
  writes there stale: copies, fills and Locks (`v9x_shadow_mark_if_held`).
- shadow16.c reads back what GDI is about to touch, not the whole stale area,
  since the program marks its view again every frame
  (`v9x_shadow_held_want`, host-tested). The area stays marked, so a nested
  access first copies out what the nest has drawn.
- For the same reason a mouse interrupt inside such a nest no longer reads
  stale pixels back: it would undo GDI's drawing. Found by reading, not seen.

| Build | Copies a second, sky | Pointer over the sky |
|---|---|---|
| `0d2a78161`, before this fix | 229, 265 | 78 %, 76 % |
| the pointer's rectangle read twice | 150, 192 | 96 %, 91 % |
| final | 229, 229 | 79 %, 78 % |

Over the dash: 268, 291 before, 267, 266 now, the pointer there 100 % of the
time. DirectDraw cuts FS98's copy along the dash into over a hundred one-row
blits a frame; rows already marked are skipped.

V9XCURSQ and the release probes pass on the final build (boot 134).

Left: a program that hides the pointer keeps its blits queued, so GDI drawing
over it could read back the frame before. No case is known. Drawing by a
program that Locks the screen has not been tried.

## 2026-12-29: old picture in the sky with the menu open, and the trail again

The owner, on `41f244c96`: with the menu open, moving the mouse over the sky
leaves pieces of an old picture; with it closed, the pointer trail is back on
the instrument panel. Two photographs show it. Evidence:
[`fs98-cursor-block-turks-2026-12-29/`](../probe/fs98-cursor-block-turks-2026-12-29/).

The old pieces are FS98's first picture, drawn while its window was still
640 x 480 and since then only in the shadow. `41f244c96` did not create them;
what it changed to let them out is not established.

### Three faults

1. **The DIB Engine saves more than the pointer.** Before it draws the pointer
   it saves 48 x 34 pixels, from 8 left of the shape and 1 above, slid inside
   the screen, and a lift writes the whole block back (`DIB_MoveCursorExt`,
   read from a Windows 98 DIBENG.DLL). The driver read back only the 32 x 32
   shape. On a move of a few pixels the old block's stale edge was written over
   the place just read back, then saved and copied out with it. Now the whole
   block is read back (`v9x_shadow_cursor_block`, host-tested).
2. **An exclusion lifts the pointer from where it was drawn, not where it was
   moved to.** A move that finds DE_BUSY set leaves it drawn at the place
   before, and `DIB_BeginAccess` lifts it there without looking at that flag.
   The driver read back and copied out the new place. Now it takes every place
   since the pointer was last drawn, and so does the read-back before the
   trail's own copy.
3. **The DIB Engine's cursor calls were taken for GDI drawing.** Its
   `MoveCursor` opens an access of its own with a rectangle that is not one.
   Inside a drawing nest that point was joined to what the nest copies out,
   and the read-back before the move was skipped.

### What was measured

| Driver | Test | Result |
|---|---|---|
| `41f244c96` | the owner's real mouse, five recordings, 6,211 moves | 42 moves without a read-back (fault 3) |
| fault 3 fixed (boot 138) | the owner's real mouse, 4,955 moves | 0 without one, and **the owner still sees both** |
| same | 250 injected moves of 5 pixels, menu open | the band swept shows FS98's previous picture (`before4.png`, top left; `before-crop.png`) |
| all three fixed (boot 139) | the same 250 moves | the sky is clean while the shadow beside it is full of the first picture (`after4.png`, top row) |

Copies a second and the pointer's time on screen, `V9XCURSQ /sample`, two runs
each: 268 and 265 at 500,120 and 510,120, 77 % and 76 %; 265 and 267 at 500,380
and 510,380, 77 % and 78 %. Over the sky it was 229 a second before. The copies
are counted from the event log, seven events to each.

V9XCURSQ's verdicts and every verdict of the release probes are the same before
and after. V9XD9 exits 1 on this card, with the failures 1.13.0 had.

### Why earlier tests looked clean

- Injected moves of 30 pixels: the old and the new block hardly overlap.
- A GDI screenshot of FS98 reads the whole picture back into the shadow, so
  nothing old is left to show. Take none before such a test.

### Not shown

- The panel's trail. The same 250 moves over the panel leave no arrow with or
  without faults 1 and 2, so that fault 2 is its cause rests on the DIB Engine's
  code and the owner's photograph of cut-off arrows.
- The `nvidia` and `vbe` packages, which use the same shadow: no card of theirs
  has run this. Faults 1 and 2 are in the code windowed programs use too. (An
  `ati` card of another generation has: next section.)
- Whether Windows 95's DIB Engine saves a block of the same size.

### The same fault without FS98, on an HP t630 (2026-12-29)

V9XCURSQ has a new case, `Case640Moves`. A program holds the screen, fills it
with one colour, and draws nothing while the pointer makes 200 moves of 5
pixels across a field and leaves it. Every pixel of the field has to be that
colour again. GX-420GI (R7E, 1002:9874), the same probe before and after:

| Driver | Old pixels in the shadow | Pixels of the field that changed | Verdict |
|---|---|---|---|
| 1.13.0 (`15281c5e8`, boot 110) | 65,312 | 32,680 | PATCHES |
| `422fd42a2` (boot 111; probe source modified, driver not) | 65,312 | 0 | CLEAN |

So the block fault is not particular to the HD 7570 or to FS98. The case does
not separate the three fixes from one another, and it does not look for the
panel's trail.

The case has to run first. On this PC GDI has the screen again (`ShadowHold` 0)
from the probe's second case on, with either driver; run fourth, the case
read NOT-TESTED. Why was not looked into.

On `422fd42a2` 9 of 9 release probe runs exit 0, as on 1.13.0. Evidence:
[`shadow-cursor-block-t630-2026-12-29/`](../probe/shadow-cursor-block-t630-2026-12-29/).
