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
