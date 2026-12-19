# A per-draw cache of PS 2.0 wide vertices: 3DMark03 790 to 826 on the 4570, V9XD9 unchanged

Date: 2026-12-18

## Why

Under a pixel shader 2.0 or 3.0, the core builds a wide vertex for every
triangle corner (`v9x_d3d_ps9_triangle`, `v9x_d3d_ps9_wide_vertex`):
- 48 floats, each assembled from four byte loads;
- all eight coordinate sets filled;
- table fog applied.

A vertex shared by several triangles was built again for each.

A cycle-counter split of the HAL on the i5-4570, made on a local
measurement branch that is not on main, put about 119 s of a 586 s 3DMark03
run in that gather: 402 million triangles at about 960 cycles each.

## The change

`V9X_D3D_PS9_CACHE` in `d3d_ps9.c`, host-tested in
`tests\host\test_d3d_ps9.c`:
- 256 slots, direct-mapped by the vertex's index in the stream (its
  address over the stride);
- tagged by address;
- a new generation per draw, so there is no clearing loop.

`v9x_d3d_ps9_begin` resets it with the layout's stride. Each corner is
looked up; on a miss it is built into its slot, fog included, as before.
The batch gets a copy either way.

Within one draw the layout, the coordinate sets and the fog do not change,
so a vertex at the same address builds the same wide vertex. The PS 1.x
sink and points and lines are unchanged.

## Measured

The i5-4570 (HD 4600), this branch's whole intel-gma set. The two HALs
differ only by this change: the base was built from the same tree with
the four files restored. SYSTEM.INI was as found (`VSync=0`).
3DMark03 3.6.2 Free with its defaults (all game tests, both CPU tests,
five feature tests), 1024x768.

| HAL | Boot | V9XD9 | 3DMark03 | D3D entry, outside the engine | Engine draws |
|---|---|---|---|---|---|
| Base | 526 | PASS, 158 rows | 790, 790 | 785, 793 Gcycles | 8.40 M, 8.39 M |
| Cache | 527-529 | PASS, 158 rows | 826, 826 | 750, 753 Gcycles | 8.74 M, 8.73 M |

Notes on the table:
- "Outside the engine" is `D3dCalls` minus `EngineDraw`, both from the
  snapshot buckets.
- Each benchmark runs for a fixed time, so the cache's run drew 4% more
  in about the same Direct3D time. Per DrawPrimitives2 call, outside the
  engine, that is 6.10 and 6.13 million cycles against 6.64 and 6.71,
  about 8.5% less.
- An engine draw costs the same (85,168 to 85,737 cycles against 85,201
  and 85,332).
- V9XD9's report is identical between the HALs in every row, pixel
  results included, apart from timing lines. It was run three times with
  the cache, the last after both 3DMark03 runs.

The gain is smaller than the gather's 119 s suggested. The cache's hit and
miss counts are kept but not reported anywhere, so its hit rate in
3DMark03 is not known.

## What went wrong on the way, not explained

On the cache HAL:
- **Boot 527:** 3DMark03, started right after V9XD9, stopped at its own
  "Timer hardware not found" message.
- **Boot 528:** after a reset, again after V9XD9, it did not reach its
  menu. When it was started again by hand, the 4570 went off the network
  (no ping) until Michael power-cycled it. What the screen showed was not
  recorded.
- **Boot 529:** a 3DMark03 start reached the menu. Both runs completed,
  and so did V9XD9 followed by a 3DMark03 start.

The `V9XTRACE.INI` fault record found after the power cycle names HAL
build `8bce7d7c-dirty`, none of the builds run that day, so it is older.

The 4570 had shown the same 3DMark03 timer message once before, with a
Radeon (boot 425, `reset` cleared it). The base HAL did not show it in
its runs here. So whether the cache has anything to do with it is open:
the failures came before 3DMark03 drew anything, and the cache runs only
in drawing.

### Follow-up, 2026-12-19: the failures follow the VelocityCore driver

VelocityCore 0.1.0 was installed on the 4570 throughout boots 527 to 535.
On boots 527 and 528 it was the 17 Dec tester build (31,499 bytes). By
the 4570's own event log, VelocityCore's session first touched the
machine on boot 529, after both failures; it updated the driver in
place then. Later the same night, on a HAL from the local measurement
branch, which does not contain this cache:
- 3DMark03 stopped at the same "Timer hardware not found" on boots 530,
  531 and 532, the last with VelocityCore's registry `Off=1`;
- after `VCSETUP /remove` it started and finished (774, boot 533);
- after a fresh `VCSETUP /install` of VelocityCore b8c79c3's package,
  whose `VELCORE.VXD` hash-matched, it started and finished (777, boot
  534), and on boot 535 also straight after 3DMark 2000 (774), the
  sequence that failed on boot 530.

So the message reproduces without the cache.

A retest on 19 Dec, reading the timer before and after every program
(VelocityCore's `VCPERIOD.EXE`), found what the message follows:
- **No program used up timer periods.**
- **The broken boots came from a `reset` with VelocityCore installed.**
  On those boots the multimedia timer did not answer at all from the
  first reading after boot (boots 537 and 539, the latter with `Off=1`).
- **No broken boots without VelocityCore.** With it removed, three
  resets gave working timers (533, 540, 541).
- **A power cycle cleared it** (538).

So boots 527 and 528 belong with that driver state, not with the cache.
How the driver could cause it is for VelocityCore to find. Boot 528's
loss of the network was not reproduced; on boot 537, in the same broken
state, 3DMark 2000 hung the machine.

## Not checked

- The cache's hit rate.
- Other DirectX 9 games, and the netbook (Gen3 at DDI 9).
- Vsync on.

## Gates

`build-host.ps1` (the new cache test failed before the code existed, then
passed) and `run-checks.ps1` (from a `subst` drive).
