# X1300 (issue 43): an older frame in a band across the top of the screen in Final Reality and System Shock 2

Date: 2026-12-06. **Fixed: the owner reports both programs right on test
build 75e43e19 and closed the issue, 2026-12-27 (last section).** Status
before that: **parked (Michael, 2026-12-06); cause not
found. Two hypotheses dead (master update mode, screen shadow); every
grab whole; the next step needs the owner watching the main benchmark.**
[GitHub issue 43](https://github.com/michaeldale/velocity9x/issues/43),
writeguide6667, the owner of M-5CAPM3 (px-one, Radeon X1300 RV515
`1002:7146`, Windows 98 SE, 800x600x16). Seen on 1.3.0 and on the
2f452225-dirty build of boot 75.

## Seen

The owner's phone videos (`Drive_12042026.zip`: `FR.mp4`, `SS2.mp4`):

- Final Reality, the tunnel and ship tests: a band about a tenth of the
  screen's height at the top shows a different, older picture in almost
  every frame.
- System Shock 2, the opening at the Ramsey Recruitment Center: walls
  pick up patches of the wrong picture and stair-stepped edges where
  they meet the ceiling, mostly near the top of the screen. The owner
  says both games show the same problem.

Grabs of SS2's frames taken by the HAL on 2026-12-05 (ten, every 150th
flip, boot 75) showed nothing wrong, though none was of the same moment
as the video. A grab reads the surface in memory, not what the display
controller sent to the monitor.

## Hypothesis

The frames are right in memory and the controller takes the new surface
address partway down the screen, so the top of each frame shows the
surface before. The flip write sequence is Linux's `rs600_page_flip`
(`rs690_scanout.c`): lock, `D1GRPH_FLIP_CONTROL` 0, both addresses,
wait for pending, unlock. Linux also writes `D1MODE_MASTER_UPDATE_MODE`
(60E4h) = 3 in `avivo_crtc_do_set_base`, commented "set pageflip to
happen only at start of vblank interval (front porch)"; for DCE4 it
writes 0, "anywhere in vblank interval". Velocity9x never wrote it. On
the X1300 the video BIOS leaves 1
([V9XRVMM after flips, boot 39](../probe/m-5capm3-rv515-2026-11-21/flips-boot39/V9XRVMM-after-flips.INI):
`R60E4=00000001`). What 1 selects is not known: AMD's R5xx register
guide on x.org refused the fetch (HTTP 403), and the Linux comments
name only 0 and 3.

## Change

`v9x_rs690_set_display_start` writes 3 to `D1MODE_MASTER_UPDATE_MODE`
before a flip if it holds anything else. The routine serves the RS690,
RV515 and R600 rows, all AVIVO controllers that Linux sets the same way.

Gates: run-checks passed on the working tree (0c920b43-dirty).

## Measured

- 2026-12-06, M-5CAPM3: the ati package from 0c920b43-dirty installed
  by `run-release-checks -Machine x1300`; 7 of 7 probe runs exit 0.
- The owner ran Final Reality and SS2 on this build (chat, 23:16 UTC):
  "There seems to be no change."
- `V9XRVMM` after those runs: `R60E4=00000003`. The write took; the band
  did not go. **The master-update-mode hypothesis is dead.** The write is
  still in the working tree (Linux's value, no measured effect either
  way); whether it stays is open.
- `V9XTRACE` after the runs (boot 76, `V9XSNA7.INI`): FR.EXE (5 Direct3D
  contexts) and SHOCK2.EXE (1); `FlipHandled=6750`,
  `FlipTakenAtDone=6747`, `FlipNotTakenAtDone=0`, `DrawsIntoPresented=0`,
  `FlipDeclined=0`. Every flip the core called done had been taken by the
  controller, and no draw went into the surface on screen. Two counters
  stand out: `LockKindPrimary=39228` (the primary surface locked, by
  whom not yet split by process) and `ScreenShadow=on`.

### Second hypothesis: the screen shadow

With the shadow on, writes to the primary go to a system-memory copy that
is copied out to the frame buffer. If a copy-out lands on a flip-chain
surface while the game owns the screen, the stale shadow content would
show in a fixed band, with clean flips and whole grabs. The shadow's
cursor copy-out during exclusive mode caused the issue 16 square
([2026-11-13 record](2026-11-13-evergreen-cursor-square-over-fullscreen-game.md)).

`C:\V9XDIAG\NOSHADOW.TXT` created and the machine reset (boot 77):
`ScreenShadow=off-marker`, `Stage=enable-ok`. The owner was asked
(chat 23:33 UTC) to run both games again and to say whether the desktop
looks normal. Owner, 23:39 UTC: "No change on both again"; in Final
Reality the spinning ship flickers as the test moves through its texture
methods, sometimes across the whole screen, and the fault then settles
near the top of the screen as in SS2; the desktop is fine. **The screen
shadow hypothesis is dead too.** `NOSHADOW.TXT` is still in place.

### Third: the top rows not drawn in some frames

If some frames leave the top rows undrawn, each flip-chain surface keeps
the picture from two flips before there, which is what the video shows.
The 2026-12-05 SS2 grabs (every 150th flip) may simply have missed such
frames. `V9XTRACE -grab:25x10` armed at 23:42 UTC (GrabInterval=25,
GrabRemaining=10); the owner asked to run Final Reality's ship test
alone. The owner was away, so Final Reality was driven over the relay
(00:00-00:20 UTC, boot 77, Michael's go-ahead to accept its licence),
one advanced test at a time, run once, with grabs armed before each:

| Test | Grabs | What they show |
|---|---|---|
| Radial blur (2D) | 25x10, then 120x5 | the logo animation, whole |
| Chaos zoomer (2D) | 50x10 | coloured zoom, whole |
| 25 pixel (3D) | 50x10 | the swirl that opens the owner's video, whole |
| Fill rate (3D) | 100x2, then 15x10 | one static swirl, whole |

Fifty-seven grabs at 640x480, none with a band or a stale strip
(scratchpad `grab-rb`, `grab-rb2`, `grab-cz`, `grab-25`, `grab-fr` of
session 2ca6e744; not kept). No one watched the monitor during these
runs, so whether the band showed on screen in them is not known. The
starburst and the spinning ship of the video are in none of these four:
they belong to the main benchmark run, which was not run.

Also read: D2 is off (`D2CRTC_CONTROL=00000100`, CRTC_EN clear), so the
monitor is on D1 and a second controller left behind (issue 21) does not
apply.

Where this leaves it: every frame grabbed in memory, in SS2 on 12-05 and
in Final Reality now, is whole; flips are taken at vertical blank by the
counters; the master update mode and the screen shadow made no
difference on screen. The next measurement needs the owner's eyes and
the grab at the same moment: the main benchmark run with grabs dense
around the ship, and the owner saying when the band shows.
`NOSHADOW.TXT` is still on the machine (removing it needs the owner or a
WININIT rename).

## Done when

The owner sees no band at the top in Final Reality or SS2, and `R60E4`
reads 3 after a flip.

## Parked (2026-12-06)

Michael parked it here. State left behind:

- The `D1MODE_MASTER_UPDATE_MODE` write is reverted in the tree: it had
  no measured effect. M-5CAPM3 still runs the 0c920b43-dirty ati set
  that carries it, which matches Linux's setting and is otherwise main.
- `NOSHADOW.TXT` is queued for a WININIT rename to `NOSHADOW.OFF` at the
  machine's next restart, which brings the screen shadow back.
- The owner was asked (chat, 00:22 UTC) to run the full benchmark when
  next at the machine and to say in which scene the band shows.

To resume: arm `V9XTRACE -grab:<n>x10` dense around that scene, have the
owner run it and watch, and compare the grab with what they saw at the
same moment.

## 2026-12-10: the main benchmark, unwatched

M-5CAPM3 on `6010cfbd`'s ati package (installed that day by the DDI 6
checks, boot 83; screen shadow on, `NOSHADOW.OFF`), so Final Reality, a
DX5 program, now draws through DrawPrimitives2. Evidence:
[`../probe/m-5capm3-gh43-2026-12-10/`](../probe/m-5capm3-gh43-2026-12-10/).

- Final Reality 1.01 (`C:\Software\finalreal`), "Turn off 2D tests",
  Direct3D On-board Accelerator, the main **Run benchmark**, driven over
  the relay. It ran to its results: 3D performance 5.61 Reality marks
  (`fr-main-results.png`).
- `V9XTRACE -grab:40x12` armed before the run: ten grabs (the slot
  limit), every 40th flip, all of the opening swirl, every one whole
  (`fr-main-swirl-grabs-sheet.png`; the black bars above and below are
  the test's letterbox). A second arming (`-grab:60x10`) part way through
  wrote no new files, so the starburst and ship scenes were not grabbed;
  why is not known.
- No one watched the monitor, so whether the band showed is not known.
- Seen in passing: an agent screenshot during the run
  (`fr-main-gdi-screenshot-during-run.png`) is black but for a 32x32
  square at the pointer holding game pixels, the issue 16 square's
  shape. That is GDI's view, not necessarily the monitor's.

Unchanged conclusion: grabs read memory, and memory has been whole every
time. What the controller sends needs either the owner's eyes, or a
probe that samples D1CRTC_STATUS_POSITION and D1GRPH_UPDATE's pending
bit during the run to say at which line each flip is taken.

## 2026-12-10: the scanout probe

`V9XRVMM /scan:<seconds>` (`rv515_mmio_probe_win32.c`): one open handle
to the probe VxD, D1CRTC_STATUS, D1CRTC_STATUS_POSITION, D1GRPH_UPDATE,
D1GRPH_PRIMARY/SECONDARY, D1GRPH_FLIP_CONTROL, V_TOTAL and
V_BLANK_START_END read together as fast as the VxD answers, and every
pending set-to-clear noted with its line. Read only. On the desktop
(800x600, `V9XRVMM-scan-desktop.INI`): 459,686 samples in 5 s (about
11 us each), VTotal 627, blank lines 627-27, no flips. During Final
Reality's main benchmark (640x480x16, VTotal 524, blank 523-27, two
buffers at D0000000 and D0096000) the game leaves the probe gaps of up to
about 520 lines between time slices.

| Run (120 s, `V9XRVMM-scan-*.INI`) | Pending flips | Cleared in blank | Cleared mid-frame |
|---|---|---|---|
| `fr-main-final`, `6010cfbd` as installed | 941 | 941 | 0 |
| `fr-main-silent`, the same | 900 | 898 | 0 (2 seen after a long gap) |
| `fr-main-mode3`, MASTER_UPDATE_MODE written 3 | 900 | 829 | 68 |
| `fr-main-inblank`, flips written only in the blank | 231 | 231 | 0 |

- **Every flip whose pending bit the probe saw was taken in the vertical
  blank** on the driver as built. The mid-frame flip hypothesis is not
  supported.
- Writing 3 to `D1MODE_MASTER_UPDATE_MODE` (Linux's value) made 68 flips
  clear mid-frame: worse on this chip. Not kept (the 12-06 trial of the
  same write also showed no improvement on screen).
- Flips written only inside the blank (the Rage IIC's window, tried in
  `i9xx_scanout.c`): no tear by construction, and most then raised no
  pending bit at all, so the controller takes a write made in the blank
  at once. No improvement to measure, so not kept.
- The probe also counts address changes with the pending bit clear on
  both sides ("NoPendingInsideActiveFrame": 222-234 on the installed
  driver). It read 528 on the write-only-in-blank build, where the
  driver provably writes only in the blank (FlipWindowClosed 22.8
  million, FlipVSyncOverridden 0), so that count follows the sampling,
  not the controller, and is no evidence.
- `V9XSNA-after-fr.INI` (boot 83, four benchmark runs on the installed
  driver): `DrawsIntoPresented=384`, `FlipNotTakenAtDone=0`. On 12-06,
  after Final Reality's advanced tests and SS2, it was 0, and on the
  write-in-blank boot 85 run it was 0 too. Which test draws into the
  presented page is not known; it is the one lead left from this run.

The X1300 was put back on the committed driver afterwards.

### The DrawsIntoPresented lead: the grab's own doing

Boot 86, `9b4f2aab`'s HAL (the same HAL code as `6010cfbd`), Final
Reality's main benchmark, V9XTRACE snapshots around each run
(`V9XSNA-boot86-*.INI`):

| Run | Grabs armed | Flips | DrawsIntoPresented |
|---|---|---|---|
| 1 | none | 20,559 | 0 |
| 2 | `-grab:40x12` | 20,505 | 192 |

192 is 16 for each of the 12 grabs: a grab, which reads the whole frame
inside the flip path, lets about 16 draws reach the page on screen. The
384 of boot 83 came from runs with grabs armed. The owner's runs had none,
so this is not the band. Whether the grab path should hold drawing off
the presented page is a question about the diagnostic only.

Where this leaves issue 43: flips are taken in the blank, the drawing is
whole in memory, and the one counter that moved belongs to the grab. The
next measurement still needs the owner's eyes on a run.

## 2026-12-10: software rendering, and the flip's wait for drawing

An owner note from 2026-12-06 (remote chat, M-5CAPM3) missed until
now: with software rendering chosen in the driver's settings the screen
is fine, only very slow. So the band needs the X1300's 3D engine.

The obvious reading is a flip that shows a frame before the engine has
finished it. The code does not allow that on this chip (read, not
measured):

- `v9x_flip_body` (`ddhal_core.c`) calls `v9x_wait_idle` and
  `v9x_render_drain` before it writes the new base, unless the flip
  is queued, and `v9x_scanout_flip_queued` answers 0 for the AVIVO
  scanout (only the Rage 128 and Evergreen queue).
- `v9x_render_drain` reaches `v9x_rs690_wait_idle` (`eng_rs690.c`):
  RBBM_STATUS idle, then the 2D destination cache flushed and polled.
- Each 3D draw ends with `v9x_rs690_build_3d_finish`: RB3D and Z
  cache FLUSH_ALL and WAIT_UNTIL 3D idle-clean, written to the FIFO.
  Nothing polls the RB3D cache for completion; idle is RBBM_STATUS
  alone. That is the one gap, and it is unmeasured.

The gap is a poor fit. An unflushed colour cache holds a few lines
from wherever the last triangles fell, not a band at the top, and the
frame grabs, taken after the same drain, were whole every time.
Software rendering also changes more than the 3D engine (no HAL
draws, so no DP2 batches and a different frame pace), so the note does
not single out the drain.

Still owed: the owner watching a run (asked 2026-12-10, no reply
yet). A trial build that waits on the RB3D cache after the drain (its
busy bit is not checked yet) would close the gap, but only the owner
can see whether it changes the band.

## 2026-12-26: draws did not wait for the flip on this chip

Status: **a fault found by reading and measured on another card; fixed in
the core; not run on an X1300, and not shown to be the band.**

`Flip` returns once the new address is written. The scanout takes it at the
next blank, and until then the monitor is still sent the old page, which on
a two-buffer chain is the next back buffer. Locks and Blts of that page wait
(`v9x_lock_flip_guard`, `v9x_blt_flip_guard`). Draws waited only in the
engines with a wait of their own: Gen3, Gen4, Haswell, ViRGE, Rage 128 and
the GCN parts. `d3d_rs690.c` (X1200, X1300, X600) had none.

`DrawsIntoPresented=0`, which the 12-06 and 12-10 entries lean on, does not
cover this: it compares the target with the page the flip *named*, not the
page it *released*.

It fits what is known of the band, by reasoning only:

- a page drawn while it is being sent shows its old picture down to where
  the beam was when the drawing landed, and the new one below: an older
  strip at the top;
- a grab is taken at the flip, when the page is finished, so it is whole;
- software rendering locks the page, and a Lock waits;
- flips are taken in the blank, as the scan probe measured.

Against it, or not explained: Final Reality clears its back buffer, and
that clear waits. In the last frames of all three 12-10 snapshots the first
draw came after the flip was done. `BltFlipWaited=17838` for 20,559 flips
leaves 2,721 frames whose clear found nothing to wait for or that had none;
which scenes those are is not recorded. The band was reported in almost
every frame of the tunnel and ship tests.

### The fix

`v9x_d3d_flip_guard` (`d3d_core.c`), before every engine draw entry: a draw
into the released page waits while the flip is pending. The Rage 128 (its
wait is in the command stream) and Gen3 (it reads the plane base again after
its own wait) say so in their limits (`flip_waits_itself`) and are left
alone. `DrawsFlipWaited` in V9XTRACE counts the draws that had to wait, so a
run on the X1300 will say how often it was exposed.

A program that draws without clearing and cannot keep up with the monitor's
rate may run slower with two buffers: its first draw now waits for the
blank, as it does on the cards that already had the wait.

### Measured on the HD 4600 (W9QI5A83, 1024x768x16, VSync=0)

dispbench DB3D `FlipSafety`, with a new case, `DrawOnly`: the `Draw` case
without its clear. `Draw` clears first, and the clear's wait hid this from
it. Haswell's own wait was taken out for the two middle rows, so that they
test the shared code alone.

| HAL | Boot | Draw: early / judged | DrawOnly: early / judged | DrawsFlipWaited |
|---|---|---|---|---|
| 1.12.0 as released | 622 | 0 / 119 | 0 / 119 | (whole boot) |
| no draw wait at all | 623 | 0 / 118 | **110 / 110** | 0 |
| the shared wait only | 624 | 0 / 118 | **0 / 119** | 120 |
| the fix as it is in the tree | 625 | 0 / 119 | 0 / 118 | 120 |

With no wait every draw was finished 3 to 5 % of a refresh after the blank;
with it, at 98 to 102 %. Evidence:
[`../probe/gh43-flip-guard-2026-12-26/`](../probe/gh43-flip-guard-2026-12-26/).
The machine is back on its released HAL (boot 626, compared byte for byte).

`Lock` read 56 to 58 early of about 119 in all four runs, against 0 in
November. All 120 found the flip pending and 58 were not for the released
page. This machine has `StartupLogo=1`, `Lock` is the first case to run, and
while the two-second logo is up the page on screen is the logo's, not the
program's. That is read from `v9x_flip_body`; a run with the logo off was
not made.

Other machines tried: the HD 7570's vsync flips do not wait at all
([its own record](2026-12-26-evergreen-hd7570-vsync-flips-do-not-wait.md)),
so nothing could be judged there; the Voodoo5 does not flip in hardware
(`FlipHandled=0`), so it is not exposed.

Gates: run-checks passed on this tree (58a7bec5-dirty).

### Owed

The owner running Final Reality and System Shock 2 on a build with this. The
PC (M-5CAPM3) was last online on 2026-12-15.

Test build 75e43e19 (ati, 1.13.0) posted on the issue on 2026-12-26 for the
owner to run
([comment](https://github.com/michaeldale/velocity9x/issues/43#issuecomment-8093593636)).

### 2026-12-27: measured on a Radeon with no wait of its own

The HD 7570 (Turks, M-P2BQPT) has its flips in hardware and had no draw
wait. Yesterday's note that its flips do not wait was the test's error
([record](2026-12-26-evergreen-hd7570-vsync-flips-do-not-wait.md)). With the
test corrected, 1024x768x16, `VSync=0`, stock HAL against this fix with
nothing taken out:

| HAL | Boot | Lock: early / judged | Draw | DrawOnly | DrawsFlipWaited |
|---|---|---|---|---|---|
| 1.12.0 `e97c11bc` | 122 | 0 / 120 | 0 / 120 | **120 / 120** | 0 |
| `75e43e19` | 123 | 0 / 120 | 0 / 120 | **0 / 120** | 120 |

Without the wait each draw was finished 3 to 5 % of a refresh after the
blank; with it, at 99 to 100 %. So the fault is in the released driver on a
Radeon, and the fix cures it there. The X1300 has the same gap by reading;
that it causes the band is still not shown.

Only `V9XHAL.DLL` was changed for this; the owner's HAL and setting were put
back.

### 2026-12-27: the owner says it is fixed

writeguide6667 installed test build 75e43e19 on the X1300 and reports that
it fixes both System Shock 2 and Final Reality, and closed the issue
([comment thread](https://github.com/michaeldale/velocity9x/issues/43)). So
the missing draw wait was the cause of the band, by the owner's eye; no
trace or photo came with it.
