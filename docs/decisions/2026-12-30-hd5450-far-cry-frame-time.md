# Far Cry on the HD 5450: the driver's cost per draw holds it back, not the card

Date: 2026-12-30. Machine: W9QI0DAD, Radeon HD 5450 (Cedar `1002:68F9`),
AMD FX-6300, Windows 98 SE; boots 210 to 212. The Far Cry demo's level
(`map fort`) at the place it starts, in the boat, nothing pressed; vsync off by
the game's own setting. Driver: main `be02f7d77`. Evidence:
`docs/probe/hd5450-far-cry-frame-time-2026-12-30/`.

The first four changes it asks for and a larger ring were made the same day:
28.7 frames a second for 15.8 ([three](#the-first-three-made),
[two](#a-larger-ring-and-only-what-changed)). Less work for the processor
[after that](#less-work-for-the-processor) gives 31.2.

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

## A larger ring, and only what changed

**The ring** was 16 KiB, about six of these draws, and is 256 KiB, in the
megabyte of the window that only the probes had used. 25.6 frames a second
became 27.7 (boot 217), the picture the same.

**The state.** A draw's stream cleared the card's state, sent the default
context, and set its own over it, some 500 dwords. `eg_3d.c` now keeps what the
card holds and gathers what a draw wants, and puts what differs just ahead of the
draw. A register the default context has, and this draw does not set, goes back
to its default. Two model cards in the host tests, one sent whole streams and one
the differences, are alike after each of some 4,000 random draws, with 69% fewer
dwords; five broken filters were each caught. Each time the driver drains the CP
it forgets what it knew, some 25 times a frame, so that a whole stream still puts
right whatever else might touch the registers. Trinity sends whole streams.

**The first try lost Far Cry's hills** (boot 218, 28.9 frames a second, a figure
that does not count). Every test program passed, the model cards agreed, and the
picture had sky where the hillsides are and a white gun. In one session with
parts of the filter switched off as the game ran, the picture was right with
every register put, known or not. Of seven groups of registers, put so one group
at a time, the constant buffers' sizes and addresses alone cured it. They are now
written as they always were: both, for each draw, ahead of the sync that drops
the constant cache.

Why is not known. The first try left the size out when it had not changed, and
wrote both after that sync; a second sync after them brought back most of the
hills and not all. V9XD9 `/hwvs` has a new row, `ConstRun`: 320 overlapping draws,
nothing read between them, whose constants alone change. It passes on the broken
build too, so nothing but a look at a game's frames shows this fault yet.

With that, 28.7 frames a second (boot 221), and the start and the shore are right.
V9XD9 191, `/hwvs` 86 and `/lost` 4 pass, none failing; V9XD32 as before.

3DMark03 gives 1,694 (1,723 with the first three): 58.6, 15.0, 9.3 and 7.2 frames
a second in its games, processor score 221 for 213. Its multi-texture fill rate
is 1,916 for 2,480 million texels a second, not explained; single texture is
unchanged. A run with a frame taken every few seconds gave 969, as one did
before these changes (1,009 for 1,675), and frames from its four games look right.

The driver still has over 80% of the samples: copying vertices and constants
18%, register reads 13%, finding textures by handle 9%. The card's own limit is
not reached.

## Ashore

Where the boat lands, bushes and palms close by, standing still; the installed
build `6d1a3464c` (the pointer's work on top of these changes, boot 225), which
draws the start and the shore right and gives 28.8 frames a second at the start.
A frame grabbed before and one after the 20 seconds show the same view.

| Milliseconds a frame | Start, 1024x768 | Shore, 1024x768 | Shore, 640x480 |
|---|---|---|---|
| Whole frame | 34.7 | 38.6 | 33.1 |
| Frames a second | 28.8 | 25.9 | 30.2 |
| The game and Windows | 6.1 | 5.9 | 6.0 |
| Register reads | 5.6 | 7.3 | 2.1 |
| Copies to the card | 6.1 | 7.4 | 7.2 |
| State gathered and compared | 4.2 | 4.6 | 4.4 |
| Textures found by handle | 3.3 | 2.5 | 2.9 |
| Constants laid out | 1.6 | 1.7 | 1.7 |
| The rest of the engine's work a draw | 3.0 | 3.5 | 3.2 |
| The core's | 4.4 | 5.1 | 4.9 |
| Commands into the ring | 0.5 | 0.6 | 0.6 |

The shore is not much slower. At the small size only the register reads change,
7.3 to 2.1, and that is nearly all of the 5.5 ms gained: what is left of the
reads is now waiting for the card, some 5 ms a frame here. Everything else is
the processor's and stays: about 31 ms, so 32 frames a second is near the most
this path gives on this PC however fast the card.

Which wait it is was not measured: the arena's turn, the ring, or the drains
before clears and flips. The arena's turn cost 0.3 ms when the card was idle most
of the frame; it may cost more now that it is not.

Not looked at: a fight, indoors, the jungle further in.

## Less work for the processor

Four changes, one build (boot 226), with main's pointer fix but not the later one
of `6d1a3464c`, which was in the figures before:

- **Textures by handle.** The table looked for a handle from the slot of its own
  number. The game has two DirectDraw objects, each numbering from 1, so the
  second's lay behind all of the first's and every lookup walked them, some 80
  slots going by where the samples fell. The slot is now a hash of both. A host
  test with two objects of 2,500 handles failed before. This table is every
  card's.
- **The state filter** compares a register with the card's as it is set, and
  looks at the draw only at what differed or what the last draw left. It puts
  the same dwords as before in the host test's 4,000 draws.
- **Pixel shader constants** are laid out for the rows the program reads.
- **Copies** use the string move and fill the last 64 bytes of each piece with
  zeros, so that no line goes over the bus in parts.

| Milliseconds a frame, 1024x768 | Start, before | Start, after | Shore, before | Shore, after |
|---|---|---|---|---|
| Whole frame | 34.7 | 32.1 | 38.6 | 34.0 |
| Frames a second | 28.8 | 31.2 | 25.9 | 29.4 |
| Register reads | 5.6 | 8.6 | 7.3 | 9.2 |
| Copies to the card | 6.1 | 5.8 | 7.4 | 6.8 |
| State gathered and compared | 4.2 | 3.1 | 4.6 | 3.5 |
| Textures found by handle | 3.3 | 0.2 | 2.5 | 0.2 |
| Constants laid out | 1.6 | 0.7 | 1.7 | 0.7 |

Without the reads the processor's part went from 29.1 to 23.5 ms at the start and
from 31.3 to 24.8 on the shore. Some 2 to 3 ms of it came back as reads: the
processor is ahead of the card more often and waits. The copies gained little,
so the lines sent in parts were not most of their cost.

The start and the shore look right. V9XD9 191, `/hwvs` 86 and `/lost` 4 pass, none
failing; V9XD32 as before. 3DMark03 was not run again on this card.

The handle slots are every card's. On the HP t630 (GCN, `1002:9874`) main
`45abd801a` (boot 128) gives the verdicts the driver before it gave (boot 127): V9XD9
191, `/hwvs` 86, `/lost` 4 and V9XD32 38 pass, none failing, `/bpp16` failing T26 on
both. 3DMark03 runs to its score and its four games look right in the frames taken
through it; with those the score, 2,333, is not one to compare. No card of
another make has run them.

## On an HD 7570

The same day, main `9074be2f3` on M-P2BQPT (remote help), an HD 7570 (Turks,
`1002:675D`), boot 143, over release 1.13.1. It is the first run of the vertex
path and of these changes on another card of the group. V9XD9 191 rows, `/hwvs`
86, `/lost` 4 and V9XD32 38 pass, none failing; V9XD32 `/bpp16` fails T26, as the
HD 5450 and the t630 do. 3DMark 2001 SE, DirectX 8, runs to 4,900; two days
before, on main `a76895ace`, it gave 3,691. Its lobby and Nature look right in
the frames taken. How much of the gain is from these changes and how much from
others since is not separated.

No DirectX 9 game's picture has been seen on it: AquaMark 3 is no longer on that
PC. The hills lost on the HD 5450 passed every test program, so that is owed.

Every Evergreen card and Trinity share this code. A Caicos, which a change to
these flushes hung once, should run V9XD32 before a release.
