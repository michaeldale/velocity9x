# HD 5770 with cloned monitors: one monitor flickers in every 3D title

Opened 2026-12-05. Reporter: alectrona6400 (GitHub issue 21, comment
7427358394 of 2026-12-04; report V9X-72E8J5 of 2026-12-05). Radeon HD 5770
Juniper `1002:68B8`, Windows Me 4.90.3000, 1.3.0 (`98d7ac50`), desktop
1600x1200x32.

Status: closed 2026-12-09. The owner reports the flicker fixed on 1.4.0
(report V9X-9Y87XT, 2026-12-07); the fix was measured on no clone setup here.

## Report

The reporter's two monitors are cloned. In Glover "along with pretty much
any other 3D title" the Dell D1626HT on the right, the main one, flickers
a lot; the Samsung SyncMaster 204B on the left does not. 3DMark 2001 SE
scores 1996. The report adds that the system is only stable with
`MaxPhysPage=40000` (1 GiB); see below.

## Reading

The Evergreen flip (`eg_scanout.c`) wrote the new page's address to
display controller D1 only. Cloned by the BIOS, a second controller scans
the same surface, and nothing moved it: that monitor kept showing the
surface that was the primary when the game started, which in a two-buffer
chain is the back buffer every other frame, the one being drawn into. One
monitor flickers, the other is clean - as reported. Which output the Dell
is on was not read; the reading needs it to be on the second controller.

## Fix

Each Evergreen flip now also writes the address to D2, D3 and D4 when that
controller's CRTC and graphics plane are on and it scans the surface D1
scanned before the flip (`v9x_eg_scanout_follows` in `eg_dma.c`,
host-tested in `test_eg_dma.c`). CRTC1 to CRTC3 sit at 0C00h, 9800h and
A400h past CRTC0 (Linux `evergreen_reg.h`); every Evergreen part has at
least four controllers. D5 and D6, and the GCN parts' controllers (engine
type VI, other layouts, not checked), are not touched. V9XTRACE's
`FlipCloneMoves` counts the second-controller writes.

## Regression check

The three Evergreen testers (M-BXMFA8, M-D7TFW4, W9QI0DAD's HD 5450) were
offline. The i5-4570's R7 250 Oland, engine type VI, takes the same
function down its D1-only branch: `run-release-checks.ps1 -Machine oland`
installed `4022e354-dirty` (boot 340 to 341) and 7 of 7 probe runs exit 0,
V9XD32 PASS at both depths (`docs/probe/eg-clone-flip-2026-12-05/`). The
Evergreen branch itself, with its reads of D2 to D4, has run on no card.

## Not done

- Not run on any Evergreen card, and not with cloned monitors anywhere; the lab has no clone setup on an
  Evergreen card. The reporter's snapshot after a 3D title should show
  `FlipCloneMoves` above zero and the Dell steady.
- The 1 GiB limit: not diagnosed. The report's snapshot has
  `MemoryKB=1048084`, so it was taken with the limit on. Whether the same
  machine is stable above 1 GiB with the `vbe` package or Windows' VGA
  driver, and what the instability looks like, are the questions to ask.
