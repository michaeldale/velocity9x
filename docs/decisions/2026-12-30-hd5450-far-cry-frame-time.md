# Far Cry on the HD 5450: the driver's cost per draw holds it back, not the card

Date: 2026-12-30. Machine: W9QI0DAD, Radeon HD 5450 (Cedar `1002:68F9`),
AMD FX-6300, Windows 98 SE; boots 210 to 212. The Far Cry demo's level
(`map fort`) at the place it starts, in the boat, nothing pressed; vsync off by
the game's own setting. Driver: main `be02f7d77`. Evidence:
`docs/probe/hd5450-far-cry-frame-time-2026-12-30/`.

Nothing is changed in the driver by this. It says what to change.

## Measured

V9XPROF samples the game's main thread about once a millisecond; the frame rate
is the driver's own flip count over 22 seconds. The game's counter on the
screen reads lower while a frame is being grabbed (8, beside an average of 20.2,
in the trial's picture), so the 7 to 13 of the
[first record](2026-12-30-hd5450-far-cry-demo.md), read off grabs, is probably low.

| Run | Frames a second | Time in V9XHAL.DLL |
|---|---|---|
| 1024x768 | 15.8 | 87.1% |
| 640x480 | 17.8 | 87.3% |
| 1024x768, trial below | 20.8 | 84.6% |

Two fifths of the pixels bring 2 frames a second, so the card's pixel work is
not the limit. The game's own modules take under 9% of the time.

A frame has 1,341 draws with a vertex shader. Where the 63 ms go at 1024x768:

| Share | Function | What it is |
|---|---|---|
| 37.5% | `v9x_eg_cp_read32` | reads of the card's registers, most of them the ring's read pointer |
| 16.8% | `v9x_d3d_eg_arena_put` | copying constants, vertices and indices to the card |
| 5.5% | `v9x_d3d_handles_find` | looking textures up by handle |
| 2.7% and 2.4% | `v9x_eg_cp_put`, `v9x_eg_pm4_put` | building and copying the commands |
| 3.5% | `v9x_ts_vs_constants`, `v9x_ts_ps20_constants` | laying out the constants |

A throwaway build counted the rest (boot 211), a frame:

- 2,698 submissions, two a draw: the draw, and its cache flush on its own.
- 668,000 dwords of commands, about 500 a draw: every draw sends the whole
  default state again. The ring holds 4,096.
- 8.6 MiB copied: vertex constants 3.4, vertices 3.4, pixel constants 1.0,
  indices 0.3, the rest rounding. Of the vertices 2.2 MiB were at the place and
  of the size last seen there; whether their contents had changed was not
  checked.
- Waits for the card: 2.9 ms for room in the ring, 0.3 ms when the 2 MiB
  arena comes round (4 times a frame), 1.5 ms in other drains. Under 5 ms of 67.
- At 1,103 of the submissions the card had nothing left to do. It was idle for
  61% of the frame at the most; the figure counts from the last submission, so
  it is a ceiling.

## The register reads are not waits

`v9x_eg_cp_put` reads the read pointer at least twice for each submission, once
for room and once for its log, about 9 microseconds together. The read comes
back only after the writes ahead of it have reached the card.

A trial build kept the last value read and read again only when it left too
little room. Same place, same picture, 20.8 frames a second for 15.8: a third
more. The trial is not in the tree. It does not reset the kept value if the
engine is started a second time, which a real change must.

## A hypothesis that died

That the arena's turn, where the driver waits for the card to finish
everything, was the cost: `vi_cp.c` reuses its arena a quarter at a time for
that reason. It is 0.3 ms a frame here, since the card has finished by then.

## What to change, by what it should bring

1. Keep the read pointer. Measured: 15.8 to 20.8.
2. Send each draw's flush with the draw, one submission for two. Not grouped
   over several draws: that hung a Caicos
   ([issue](../issues/2026-11-22-caicos-hd7470-hangs-in-direct3d-from-0.56.1.md)).
3. Copy the constants a shader reads and has had changed, not the whole table,
   as [GCN does](2026-12-26-gcn-vertex-constant-rows.md).
4. Send only the state that changed since the last draw, as `vi_3d.c` does.
5. Keep vertex buffers on the card. The largest change, and the last.

Only the first is measured. The card's own limit is not known: it is idle too
much now to show it. All five are in code that every Evergreen card shares, and
Trinity in part, so each needs the test programs, and a run on more than Cedar
before a release.

One view was measured. Ashore, among the trees, has not been profiled.
