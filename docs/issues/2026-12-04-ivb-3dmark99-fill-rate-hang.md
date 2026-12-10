# HD 4000 / HD 4600: 3DMark 99 freezes the machine at the fill-rate test

Date: 2026-12-04. Status: **fixed, merged to main b08bc3bd (branch
`hsw-hang-record`), by writing i915's Gen7 render workarounds; measured on the reporter's HD
4000 with vsync off (two runs completed after four freezes in a row);
the HD 4600 not run.**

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

## A hang record: the render engine stuck in a flush, the GAM busy

Michael: "Do it". `eng_hsw.c` gains `v9x_hsw_trace_hang`, called at the
first timeout of either wait (blitter `HSWB`, render `HSW3`), appending
`[Velocity9xHswHang]` to the fault dump (`v9x_trace_flush_keys`, new in
`ddhal_core.c`): the status page's sequences, both rings' registers
(Vol 2c offsets; IPEHR, INSTDONE, BBADDR, EIR, the fault registers at
i915's offsets), reads only. Deployed with run-release-checks (boots
28-29, probes unchanged). 3DMark 99 limited to Fill Rate and Texture
Rendering Speed, vsync off.

- Boot 29 ([V9XTRACE-boot29-record1.INI](../probe/2026-12-04-3dmark99-freeze-m-p2bqpt/V9XTRACE-boot29-record1.INI)):
  froze at once; owner: "same spot, texture rendering". `HSW3`, the
  fault dump complete, but none of the record: it read every register
  before writing anything.
- Rebuilt to write each key as it is read. Boot 31
  ([V9XTRACE-boot31-record2.INI](../probe/2026-12-04-3dmark99-freeze-m-p2bqpt/V9XTRACE-boot31-record2.INI)):
  froze again in the texture test, `HSW3`, and the record stops after
  `RcsFault`, before the blitter's HEAD:

| Key | Value | Reading |
| --- | --- | --- |
| RcsDone / RcsSent | AED2 / AED4 | two batches outstanding |
| RcsActhd | 03EB1B9C | inside the reserve's batch slots |
| RcsIpehr | 7A000003 | executing a PIPE_CONTROL |
| RcsInstdone | FFF7FFFF | only bit 19 not done: GAM (IGT `init_gen7_instdone`) |
| RcsEir, RcsFault, RcsIpeir | 0 | no error, no page fault reported |

So the render engine sits in a batch-ending PIPE_CONTROL (the RT flush
with CS stall, or the post-sync write) with the memory arbiter not
finishing, and the CPU's next read of a GPU register (the blitter's
ring HEAD) never returned. That last part is the whole-machine freeze:
in the boot-26 capture the record never read the blitter and was
written complete, and the machine froze afterwards anyway (the next
blit or flip touches the blitter). The cause is therefore a memory
access by the render engine that does not complete; which one is not
known.

Checked and ruled out: the stolen-reserved range (1082C0h, DF900007)
is the top megabyte of stolen memory, above the reserve and the heap
(`ProtectedBytes=00100000`), so the heap does not reach it; Ivy Bridge
has no system-memory texture pool (`v9x_intel_pool_setup` is the HD
4600's only).

Next build: the record reads the stuck slot's batch up to ACTHD and its
target and texture surface states before any further register, and the
blitter last, to name the memory the flush is waiting on.

## The batch the engine stopped in (boot 33)

Boot 33 froze in the texture test again ("it made it much further ...
16MB?"); [V9XTRACE-boot33-record3.INI](../probe/2026-12-04-3dmark99-freeze-m-p2bqpt/V9XTRACE-boot33-record3.INI)
has the whole batch and stops, again, at the first blitter register.

- ACTHD `03EB1B9C` both times (boots 31 and 33): slot 1's batch at
  reserve 11800h, offset 39Ch, the `PIPE_CONTROL` with CS stall and
  stall-at-scoreboard after the draw's RT-flush CS-stall
  `PIPE_CONTROL`: the engine drains the pipeline after the draw and the
  drain never ends. INSTDONE FFF7FFFFh (GAM), SC_INSTDONE FFFFFE9Eh,
  ROW_INSTDONE FE10FFFCh.
- The draw: a 6-vertex triangle list. Depth buffer D16 800x600 pitch
  1664 at 2C0000h; vertex buffer in the reserve, bounds exact; texture
  2D B5G6R5 256x256 pitch 512 at 0136AE40h; drawing rectangle 800x600.
  Every address inside stolen memory; nothing out of range.
- The stuck batch is sequence 7BFB4h, about 508,000 batches into the
  boot: not a bad command but a rare event that the texture test's
  batch rate reaches in a minute.

## Cause: none of i915's Gen7 workarounds were written

Linux's i915 writes a list of render workarounds before it uses an Ivy
Bridge or Haswell render engine, several named for render hangs
(`WaDisableRHWOOptimizationForRenderHang:ivb`,
`WaDisable_RenderCache_OperationalFlush:ivb,vlv,hsw`,
`WaForceL3Serialization:ivb`, the L3 control and chicken mode,
`WaVSThreadDispatchOverride`, `WaDisableEarlyCull`,
`WaDisable4x2SubspanOptimization`, `WaBCSVCSTlbInvalidationMode`, DOP
and RCZ clock gating, `WaDisableBackToBackFlipFix`). This driver wrote
none of them.

`src/chipsets/intel/hsw_wa.c` (new, pure, host-tested in
`test_intel_hsw.c` against i915 v6.6's values) holds i915's lists:
GRAPHICS_VER 7's common six, Ivy Bridge's eleven plus GT1's or GT2's
one, Haswell's six. `d3d_hsw.c` writes them once per ring open before
the initialising batch (not on Sandy Bridge, whose list is Gen6's).

Deployed by run-release-checks (boot 35): every probe passes, no
verdict changed from 1.3.0
([summary](../probe/2026-12-04-3dmark99-freeze-m-p2bqpt/release-checks-workarounds.md)).
Then, vsync off throughout:

- Fill Rate and Texture Rendering Speed, five repeats, title screens
  off: completed, 04:58-05:02 UTC
  ([watch](../probe/2026-12-04-3dmark99-freeze-m-p2bqpt/watch-workarounds-texture-x5.txt)),
  6,381 3DRasterMarks. The runs on boots 29, 31 and 33 froze within one
  or two minutes, in that test.
- The whole default benchmark: completed, 05:05-05:10
  ([watch](../probe/2026-12-04-3dmark99-freeze-m-p2bqpt/watch-workarounds-full.txt)),
  10,072 3DMarks, 45,773 CPU 3DMarks; the owner remembered "10k+" from
  vsync-off runs before 0.57.

Two completed runs after four freezes in a row is strong evidence, not
a count: the owner has been asked to run it more. Which workaround
matters was not separated. Not run on a Haswell (the owner's HD 4600
has the same freeze; its list is i915's and untested here). The
blitter-read CPU hang after a stall remains: with the stall gone it does
not arise, but any future render hang will still freeze the machine.
SYSTEM.INI was restored byte for byte after the runs.

## The HD 4600 at vsync off (2026-12-11)

The i5-4570, boot 472: driver main `a0d9f43f`, HAL `f8dadb4a-dirty`
(Haswell's PS 3.0 and framebuffer alpha), both with `hsw_wa.c`.
`[Velocity9x] VSync=2` written to SYSTEM.INI for the run. 3DMark 99 Max,
the default benchmark with every test, 800x600 16-bit, 16-bit Z, triple
buffer: completed in about five minutes (23:01-23:06 UTC), **22,808
3DMarks, 122,247 CPU 3DMarks**, the machine answering throughout
([watch](../probe/hd4600-3dmark99-vsync-off-2026-12-11/watch-full.txt),
[score](../probe/hd4600-3dmark99-vsync-off-2026-12-11/score-run1.png)).
The snapshot taken after it
([V9XSNA7](../probe/hd4600-3dmark99-vsync-off-2026-12-11/V9XSNA7-after-run1.INI))
has `VSync=2`, `FlipVSyncOverridden=85714`, and no engine timeouts or
resets since boot; its counters cover the whole boot (V9XD9, V9XD32,
3DMark03 ran earlier).

One run, after the owner's report that the HD 4600 froze there "always"
at vsync off. Nothing on this machine was run before the fix, so this
says the workaround build passes, not that the HD 4600 froze before it.
SYSTEM.INI was put back byte for byte (SHA-256 `8A6BA854...`).
