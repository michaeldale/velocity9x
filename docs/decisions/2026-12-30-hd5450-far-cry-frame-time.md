# Far Cry on the HD 5450: the driver's cost per draw holds it back, not the card

Date: 2026-12-30. Machine: W9QI0DAD, Radeon HD 5450 (Cedar `1002:68F9`),
AMD FX-6300, Windows 98 SE; boots 210 to 212. The Far Cry demo's level
(`map fort`) at the place it starts, in the boat, nothing pressed; vsync off by
the game's own setting. Driver: main `be02f7d77`. Evidence:
`docs/probe/hd5450-far-cry-frame-time-2026-12-30/`.

The first three changes it asks for were made the same day and give 25.6
frames a second for 15.8 ([below](#the-first-three-made)).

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
more. It did not reset the kept value when the engine is started a second time;
the change made does.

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

## The first three, made

- The read pointer is kept, and read again only when the room it leaves is too
  little. Both start-ups set it to zero with the ring.
- A draw's flush goes into the ring behind it under one write of the write
  pointer. The dwords and their order are what they were, so the card is told
  the same. Trinity, whose flushes cover several draws, keeps its own way.
- The translator notes the last row of the table a program reads
  (`constant_rows`), and the driver copies those, with the fog colour's row or
  the point and fog figures when they are used. The places in the table are
  what they were; the rest is not written, and nothing reads it. A vertex
  shader with table fog copied 4,352 bytes for its few constants, as the
  figures are in rows 256 and 257. One that indexes its constants still takes
  all 256.

The host tests fill every row said to be unread with junk. The first count was
taken from the finished list, where a constant is numbered from the lines its
clause locks: every 3.0 program past c31 failed. No vertex program did, since
all the random ones used a0; half of them do not now, and those failed too
until the row was noted where its place is known.

| Boot 214, 1024x768 | Before | After |
|---|---|---|
| Frames a second | 15.8 | 25.6 |
| Milliseconds a frame in register reads | 23.7 | 6.8 |
| Milliseconds a frame in copies to the card | 10.6 | 7.2 |

V9XD9 191 rows, `/hwvs` 84, `/lost` 4 and V9XD32 at 32 bpp pass, none failing;
V9XD32 `/bpp16` fails T26 as before.

3DMark03 ran to its score, 1,723 (1,675 before): 56.7, 15.8, 9.6 and 7.2 frames a
second in its games. Its processor score is 213. It had fallen from 191 to 125
when the vertices went to the card, which the
[record of that](2026-12-29-terascale-vertex-shaders.md) left mostly
unexplained: this was the cost.

Ashore, the bushes, the hut, the jetty and the soldiers on it look right. When
the soldiers have shot the player the screen stays white but for the game's
pointer. The driver before these changes gives the same (boot 215), and the
frame's draw list has the game drawing one white rectangle over the screen
with no texture, so it is not this change. Whether the game means it, started
as it is by a console command, is not known. The frame rate ashore was not
measured.

The reads left are mostly the wait for room in the ring, which holds about six
draws. Not looked into. The driver still has 84% of the samples, so the card's
own limit is not reached.

Every Evergreen card and Trinity share this code; only the HD 5450 has run it.
A Caicos, which a change to these flushes hung once, should run V9XD32 before a
release.
