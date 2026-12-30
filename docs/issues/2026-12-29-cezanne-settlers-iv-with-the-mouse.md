# Cezanne: Settlers IV stutters and flickers while the mouse moves

Date: 2026-12-29. M-VEYK4N (Ryzen 9 5900HX, `1002:1638`, GitHub issue 27).

Status: open for the pointer's flicker only. The slow dragging and the glitches are
fixed in `02b9fd2e5`, confirmed by the owner.

## Reported

In the remote-help chat, on the builds of this day:

| Build | The owner |
|---|---|
| `55809722b` | the black marks are gone; the default pointer lags, the sword pointer "moves fast" |
| `8e13eb689` | "The mousepointer is now fast. But flickers a little" |
| `930bc2df4` | the pointer still flickers; "When moving the map view with the mouse its a little bit stuttering" |
| `930bc2df4`, a higher resolution and hardware support on | "for a few seconds a black drawing on the map when changing the view with the mouse. But it refreshes" |

And: "As long as I use no mouse. Everything moves clear and fast".

Whether the black map is older than these builds is not known; asked. The
settings were changed in the same session.

## What is known

- The black marks went with a build that has `422fd42a2` (the block the DIB
  Engine saves under the pointer) and much else since 1.13.0. Which change did
  it is not shown.
- The pointer stopped lagging with the streaming reads, so it likely goes
  through [the keyed blit](2026-12-29-keyed-blits-read-video-memory-by-the-byte.md).
- With hardware support the game uses Direct3D. No engine reset or timeout in
  the snapshot taken after it.

## A guess, not tested

A pointer erased and drawn again on the visible page flickers by itself, and
the wait for a pending flip does not cover that page.

## Next

- A frame capture of the visible page while the pointer moves, which
  `-grab` does not give: it takes presented frames.
- 1.13.0 with the same settings, for the black map. This before a release.
- The older pointer report on this PC may be related:
  [Media Player](2026-12-20-cezanne-pointer-trails-during-video.md).

Snapshots: [`../probe/cezanne-moorfrosch-2026-12-29/`](../probe/cezanne-moorfrosch-2026-12-29/).

## 2026-12-30: the slow dragging is a copy in single bytes

The owner, more exactly: it is slow in software and in hardware mode alike,
only while the map is dragged with the mouse, and the black map came once.

V9XPROF on M-VEYK4N, `930bc2df4`, 832,607 samples, 15 minutes with much
dragging. V9XHAL.DLL has 71.4%:

| Share of all samples | Where |
|---|---|
| 40.8% | `v9x_copy_row`, its two byte loops |
| 14.0% | the keyed copy's streaming load |
| 10.1% | a register read, by its place the wait for a flip |

`v9x_copy_row` moves DWORDs only where both ends lie on one. At 16 bpp a
picture moved sideways by an odd number of pixels never has that, and the whole
row went by the byte.

**The card would do it, but declines.** `scroll.c` moves 780x380 pixels at
16 bpp inside one surface, on the t630 with `930bc2df4`; every pixel right:

| Moved by | Time for one |
|---|---|
| 2 or -2 across; 1 or -1 down | 0.13 ms |
| 1 or -1 across | 311 to 325 ms |
| 3, 5 and -7, -2 | 257 to 265 ms |

`v9x_eg_dma_plan_copy` takes an overlapping copy only by the DWORD: "only the
dword copy was measured overlapping". So an odd move that overlaps goes to the
CPU. Keys that scroll in even steps would stay on the card; that the game's do
is not checked.

**The CPU's copy** now reads whole blocks whatever the ends, as the keyed one
does (`v9x_blt_row_copy`). Every family has it.

**Not done:** the odd overlapping copy on the card. Two byte copies through
spare video memory would keep each from overlapping. It would be far faster
than any CPU copy, and needs measuring on each engine that has the planner.

**The glitches** are another fault, of the card's copy:
[a full-width picture moved down repeats one strip](2026-12-30-radeon-full-width-copy-down-repeats.md).

On the t630 with the CPU copy fixed, `49a837795`, an odd move takes 32 to 34 ms,
against 257 to 325 before, with no pixel wrong.

Files: [`../probe/settlers-iv-drag-2026-12-30/`](../probe/settlers-iv-drag-2026-12-30/).

## 2026-12-30, on `02b9fd2e5`

`scroll.c` on M-VEYK4N, boot 371: an odd move takes 5.6 to 9.8 ms, against 520 to
685 on `930bc2df4`, every pixel right. An even one stays at 0.05 ms.

The owner: "Yes it's fast and smooth", "Everything else works now without
problems".

**The pointer still flickers.** "When looking at the mousepointer it changes for a
frame to a black or white square then back. Most times it flickers to
invisible." A pointer erased and drawn again on the visible page could explain
that it vanishes. It does not explain the square, which looks like the pointer's
picture without its transparent colour, or before it is ready. Neither is
measured. Next: how the game draws it, from its program file and a log of its
blits near the pointer.
