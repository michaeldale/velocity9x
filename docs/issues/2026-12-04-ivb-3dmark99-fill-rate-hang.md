# HD 4000 / HD 4600: 3DMark 99 freezes the machine at the fill-rate test

Date: 2026-12-04. Status: **open; reported, one fault capture read, not
reproduced here.**

## Seen

Roman (remote help M-P2BQPT, desktop Ivy Bridge HD 4000 `8086:0162`,
Windows 98 SE, `intel-gma` 1.3.0 `98d7ac50` installed by the updater),
in `v9x_issues.doc` on his desktop, 2026-12-04:

- 3DMark 99 Max stops at the texture fill-rate test (the spinning
  tiles), with 16 MB or 32 MB textures. With vsync off it always stops;
  with vsync on, sometimes. The whole machine freezes; only a hard reset
  helps.
- The same on his other machine, a Haswell HD 4600.
- He believes it is a regression since about 0.57: 3DMark 99 used to
  finish either way.
- Scores: he remembers 10k+ 3DMarks and ~130k CPU 3DMarks; now 5,500 to
  6,000 and ~50,000, perhaps only because the runs that finish now are
  the vsync-on ones.
- 3DMark 2000 always finishes.

## The fault capture on the machine

`C:\V9XDIAG\V9XTRACE.INI` (build 98d7ac50, so from 1.3.0; its time is
not known), fetched read-only:

- `FaultCode=0x48535733` ("HSW3"): `d3d_hsw.c`'s
  `v9x_d3d_hsw_quarantine`, written the first time a wait for the
  render engine times out (`EngineIdleTimeouts=1`). The engine is then
  marked invalid. `FaultAddress=0xFDC006F8` is the RCS ring head at
  that moment.
- Mode 800x600x16 (3DMark 99's default).
- The event ring before it repeats one frame shape: `Lock` 441h,
  `Blt` 02000000h (colour fill), `D3dDrawPrimitives` (1Ah or 9 batches),
  `Flip`. The last event is a `D3dDrawPrimitives` enter.

So at least once on 1.3.0 the render engine stopped completing work in
a 3DMark 99-shaped frame. Whether that capture is from the reported
freeze, and why a quarantined engine still leaves the whole machine
frozen, is not known.

## Next

Reproduce on M-P2BQPT (remote help, owner offered testing): 3DMark 99
with vsync off, fill-rate test alone, with the engine's state captured
before the freeze if possible. Search older records for the Haswell
3DMark 99 runs (2026-10-17) and what changed in the Gen7 path around
0.57.

## A lead from the changelog (desk study, 2026-12-04)

0.57.0 (2026-11-19), the release the owner names, changed exactly the
path a vsync-off run takes on the HD 4600 and HD 4000:

- vsync off now flips into a copy target: the plane scans a
  screen-sized block, and each flipped frame is copied into it by the
  blitter, taken only while a game flips unsynced
  ([record](../decisions/2026-11-19-haswell-vsync-off-async-flips.md));
- an unsynced flip is held until the chip reports it taken.

Both are on the path that always freezes here (vsync off), and the
fill-rate test flips faster than anything else in 3DMark 99. The fault
capture is a render-engine timeout, so the next question is how the
render engine and the blitter order their work on the same buffers in
that path (a render waiting on a blit that never completes, or the
reverse). Not tested; the owner has been asked to allow a freeze test.

## Reproduced on M-P2BQPT, vsync off (2026-12-04, 03:07 UTC)

Michael's go-ahead; the owner told by chat first. Boot 26 runs main's
`cb4a08c2-dirty` set (the FS98 colour-key fix; nothing on the flip path
changed since 1.3.0). `[Velocity9x] VSync=2` (off) added to SYSTEM.INI,
backup `SYSTEM.V9X`; the old `V9XTRACE.INI` kept as `V9XTRACE.OLD` and
replaced by a placeholder. 3DMark 99 Max, a new benchmark with the
defaults (800x600x16, 16-bit Z, triple buffer, every test), started at
03:07:50.

The agent answered at 03:07:58, 03:08:56, 03:09:50 and 03:10:47 with
the benchmark's display window up, then not for about two minutes, then
answered from boot 27, uptime 27 s ([watch.txt](../probe/2026-12-04-3dmark99-freeze-m-p2bqpt/watch.txt)).
Whether the owner reset it or something else did is asked. From about
3 minutes into a default run, the freeze falls in the test sequence
after the two game tests, as the owner reports, though which test was
on screen was not seen.

The new capture ([V9XTRACE-boot26-vsync-off.INI](../probe/2026-12-04-3dmark99-freeze-m-p2bqpt/V9XTRACE-boot26-vsync-off.INI)):

- `FaultCode=0x48535742` ("HSWB"): `eng_hsw.c`'s `v9x_hsw_wait_idle`
  timed out (`EngineIdleTimeouts=1`) waiting for both rings idle;
  `FaultAddress=0xFCC00140` is `v9x_hsw_busy_head`, the render ring's
  head when the render ring is the busy one, else the blitter's.
- 800x600x16. `LastEnterId=0x0C`, detail 441h: a DirectDraw `Lock`
  entered and never returned. The ring before it repeats Lock, Unlock,
  Flip, Lock, Unlock, a colour-fill `Blt` (02000000h), and
  `D3dDrawPrimitives` of 4 batches: a frame with few draws and
  constant flipping.
- 1.3.0's capture on the same machine ([V9XTRACE-1.3.0.INI](../probe/2026-12-04-3dmark99-freeze-m-p2bqpt/V9XTRACE-1.3.0.INI))
  was the render path's own timeout ("HSW3"), in the same frame shape
  with 9 to 26 batches.

So one or both engines stop completing work in that frame, and the
first wait to notice gives the engine up; the machine still freezes
whole after that, which a quarantined engine alone does not explain.
After the reset SYSTEM.INI was put back byte for byte (VSync line
removed).

Not yet done: the same run with vsync on (owner: sometimes completes),
which would say whether the 0.57.0 vsync-off copy path is required; and
reading which ring `FCC00140` belongs to (render or blitter head).

Owner, 03:16 UTC: he came back to 3DMark 99 frozen "at the texture
fill test again (4x4 grid stage)" and hard-reset it; "it is in line
with my own observations". So this run is the reported freeze, at the
reported test.

## The same run with vsync on: completed (2026-12-04, 03:36 UTC)

Boot 27, the same set, `[Velocity9x] VSync=1` (on), `V9XTRACE.INI`
replaced by a placeholder again; a new default benchmark started at
03:36:05. The "3DMark 99 Max Overall Score" window was up by 03:39:59
with the machine answering throughout
([watch-vsync-on-1.txt](../probe/2026-12-04-3dmark99-freeze-m-p2bqpt/watch-vsync-on-1.txt),
[-2.txt](../probe/2026-12-04-3dmark99-freeze-m-p2bqpt/watch-vsync-on-2.txt)).
No fault capture (the placeholder was still there); the snapshot after
([V9XSNA7-vsync-on.INI](../probe/2026-12-04-3dmark99-freeze-m-p2bqpt/V9XSNA7-vsync-on.INI))
has `VSync=1`, `DrawsFlipWaited=9308` and no engine timeout. The owner,
watching: "around 6,000 gpumarks, and 110k+ cpu marks". SYSTEM.INI was
put back byte for byte afterwards.

One run each way: vsync off froze, vsync on completed. The owner says
vsync on also freezes sometimes, always at the texture fill test ("never
the wipeout scene, or the shooting gallery"), only less often. So vsync
off raises the odds but is not shown to be required, and one completed
run does not separate the two. The fill-rate test is the trigger in
both modes; what it does differently from the game tests (very few
draws per frame, flipping as fast as the engine allows) is where to
look next.
