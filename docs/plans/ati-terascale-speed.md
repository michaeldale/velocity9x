# Radeon HD 5000 to HD 7000 (not GCN): DirectX 9 speed, and what is left

Status: PARKED by Michael, 2026-12-30. Far Cry's level went from 15.8 to 31.2
frames a second at its start on the HD 5450 that day, and is 29.4 on the shore.
Everything done is on GitLab main; nothing is half built. The record is
[here](../decisions/2026-12-30-hd5450-far-cry-frame-time.md), with the figures.

## Speed, by what it should bring

1. **The waits for the card**, some 9 ms of the shore's 34. All that is known is
   that they are register reads that shrink at 640x480. Which it is has to be
   measured first: the arena's turn (`v9x_eg_cp_vertex_space` drains everything
   when its 2 MiB come round), the ring's room, or the drains before clears and
   flips. If it is the arena, `vi_cp.c` has the pattern: a quarter at a time,
   each behind a fence.
2. **Copies of vertices, indices and constants**, 6 to 7 ms. Buffers kept on the
   card would end most of it, as GCN's do
   ([plan](ati-gcn-resident-vertex-buffers.md)). The largest step. Filling whole
   lines gained little.
3. **The state filter**, 3 to 3.5 ms. Off since 2027-01-01, as the main suspect
   for a CP stall
   ([issue](../issues/2026-12-31-hd5450-cp-stall-3dmark2001.md)); it has to be
   cleared or its fault found before it is used again. The builders still set every register for
   each draw; not calling them for what has not changed is the next step.

## Must run before a release

- **A Caicos** (HD 6450, 7450, 7470): V9XD32 and V9XD9. Released 0.56.1 hung one
  over the cache flushes
  ([issue](../issues/2026-11-22-caicos-hd7470-hangs-in-direct3d-from-0.56.1.md)).
  The flush now goes in behind its draw under one write pointer; the dwords are
  the same. M-P2BQPT has held an HD 6450; its owner has not been asked.
- **Trinity**: its ring is 256 KiB too, and its read pointer is kept. It does not
  use the state filter. Not run since.
- **A DirectX 9 game or benchmark on another card of the group.** The HD 7570
  passes every test, but its picture was only seen in 3DMark 2001 SE.
- **The hashed texture handles on an Intel and an NVIDIA card.** Every card
  shares them; the HD 5450 and the t630 have run them.

## Not explained

- **The constant buffers.** With their size and address filtered like other
  registers the HD 5450 lost Far Cry's hills, and every test passed. Putting both
  for each draw ahead of the sync cures it. V9XD9's `ConstRun` does not show the
  fault. So a change to what a draw sends needs a game's frames looked at.
- **3DMark03's multi-texture fill rate** went from 2,480 to 1,916 million texels a
  second between the first three changes and the ring with the filter. Single
  texture did not move. Not run since.
- **V9XD32 `/bpp16` row T26**
  ([issue](../issues/2026-12-29-hd5450-no-32-bit-device-in-a-16-bit-mode.md)):
  three Radeons fail it.

## Far Cry, not looked at

- A fight, indoors, and the jungle further in.
- One bush of solid blue after a swim
  ([issue](../issues/2026-12-30-far-cry-blue-bush-after-water.md)).
- The white screen once the player has been shot. The game draws it, with the
  driver before these changes too. Whether it means to is not known.

## Older, still owed on the HD 5450

- AquaMark 3's frames 3870 and 4120, for the fog patches
  ([issue](../issues/2026-12-29-terascale-aquamark3-fog-patches.md)).
- Unplugging the monitor at an idle desktop
  ([issue](../issues/2026-12-24-ati-machines-stop-when-the-monitor-is-moved.md)).
- Trinity's and the R6xx and R7xx's own shader work is parked separately
  ([plan](ati-terascale-ps11.md), steps 9 to 11).

## Picking it up

- W9QI0DAD (10.0.1.172) has the Far Cry demo, 3DMark03 and AquaMark 3. Its driver
  is boot 226's: `45abd801a`'s code, built before it was committed.
- The tools were made in the git-ignored `build\farcry-demo` of the worktree
  `velocity9x-wt\hd5450`: `prof.ps1` and `prof-ashore.ps1` profile the two views,
  `funcs-sym.py` names the functions, `views.py` gives milliseconds a frame. They and the
  patches that count waits and switch parts of the filter while the game runs are
  in the record's evidence folder.
- Gate a committed, clean tree: `-dirty` in the build id takes the `nvidia`
  driver's `_TEXT` over its budget.
