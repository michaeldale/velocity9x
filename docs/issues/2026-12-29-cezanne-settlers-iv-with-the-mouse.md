# Cezanne: Settlers IV stutters and flickers while the mouse moves

Date: 2026-12-29. M-VEYK4N (Ryzen 9 5900HX, `1002:1638`, GitHub issue 27).

Status: open. Reported by the owner, not reproduced; nothing measured says why.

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
