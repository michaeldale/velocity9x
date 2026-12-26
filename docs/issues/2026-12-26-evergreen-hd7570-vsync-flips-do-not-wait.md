# HD 7570: a flip with vsync on is called done at once

Date: 2026-12-26. Status: **closed 2026-12-27: not a driver fault.** The flips wait; the
test misread them. See the end.

M-P2BQPT, Radeon HD 7570 (Turks), Windows 98 SE, the ati package of
`e97c11bc` (1.12.0), 1024x768x16, `VSync=0` (the program's own choice; the
owner's setting is `VSync=2`, changed for this run and put back byte for
byte). Found while looking for a second card to test
[GitHub issue 43](2026-12-06-github-43-x1300-stale-band-at-top.md) on.

## Measured

dispbench DB3D `FlipSafety`, boot 121
([reports](../probe/gh43-flip-guard-2026-12-26/)):

- Back-to-back flips that ask for vsync come 3 % of a refresh apart
  (`FlipIntervalPercentOfRefresh=3`; 100 on the HD 4600), so the check
  answers `flip-not-vsynced` and judges nothing.
- The vertical blank itself is found and right: 60 Hz, 96 % of a refresh
  from a blank's end to the next one's start.
- `FlipHandled=189`, `FlipDoneFirstPoll=181`, `FlipTakenAtDone=188`,
  `FlipVSyncOverridden=0`: the first read of `GRPH_UPDATE` after the write
  already has the pending bit clear.

At `VSync=2`, boot 120, the interval was 0 %, as that setting asks.

## Not known

- Whether the controller takes the address at once (a tear), or the pending
  bit rises later than the first read and the flip is taken at the blank
  after all. Either way the core believes the flip is done, so nothing that
  waits for a flip - Lock, Blt, or a draw - waits on this card.
- Whether the other cards on this path (HD 5450, 5570, 5770, 6450, 6950,
  7470, 7660D) do the same. No `FlipSafety` run on them was found in the records.

## Next

Read `GRPH_UPDATE`, `GRPH_FLIP_CONTROL` and the scan line together after a
flip, as `V9XRVMM /scan` did on the X1300, before changing anything.

## 2026-12-27: the flips wait; the test was wrong

The 60 back-to-back flips above took 97,378,645 cycles, and a refresh is
48,540,866: two refreshes to within 0.6 %, in all three runs. The
controller takes a flip anywhere inside the blank, so about 30 quick ones
fit in each, and the mean spacing reads 3 %. That is what
`MASTER_UPDATE_MODE` = 0 means (Linux radeon: "set pageflip to happen
anywhere in vblank interval"). The HD 5450's and HD 7470's register dumps
of October read 0 there. This card's was not read.

It also explains the counters: 181 flips done at the first poll, and 26,749
"still drawing" answers for the few that met the end of a blank.

dispbench's `FlipSafety` now flips twice as a blank ends and asks whether
the second waits (`SecondFlipPercentOfRefresh`). On this card, same
settings, boot 122: 96 %, where the next blank starts. Lock and Draw are
held, 0 early of 120 each.

What the card did have is [issue 43's fault](2026-12-06-github-43-x1300-stale-band-at-top.md):
a draw with no clear before it did not wait. Measured and fixed there.

`FlipInterval` still judges by mean spacing and will answer
`vsync-not-waited` on such a card.
