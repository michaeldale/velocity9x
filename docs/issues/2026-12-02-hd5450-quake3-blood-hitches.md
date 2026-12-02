# HD 5450: Quake 3 hitches when blood and gibs are on screen

Date: 2026-12-02. Status: open, parked by Michael the same day.

Machine: the i5-4570 (W9QI5A83), HD 5450 (Cedar 1002:68F9) on the ati
set from 03885f07-dirty (boot 315), Quake 3 demo 1.11 at 1024x768,
HDMI into the MS2109 capture. Found by Michael playing q3dm1 with bots.

## What was seen

Michael: short freezes "in some views", noticed after adding bots; he
thinks the blood causes them.

- OBS capture `Y:/MWD/videos/obs/2026-12-02 21-12-28.mkv` (27 s): the
  capture changes 29-31 times a second (the MS2109 delivers 30) except
  two still runs of 100 ms and 67 ms at 15.4 s, the moment a rocket
  kill throws blood and gibs. Contact sheet frames show the explosion.
  The longer still stretches in that file are menus and the death
  camera, not freezes.
- `demo001` (q3dm7, other players fighting) recorded the same way showed
  no still run of 100 ms or more in 50 s.

## What the GL log shows (V9XGL.LOG, 10 s intervals)

- No CPU-path batches, no refused batches, no texture evictions in any
  interval.
- With bots in, Quake 3 creates 1-8 small textures per 10 s while
  playing (teximage 1-30 calls, 5-13 ms of upload per interval): small,
  not the size of the hitches.
- Every draw goes to the CP at about 67 us each (iface-ms 5,285 over
  78,983 draws in a 10 s interval standing in q3dm1; draw-ms is ~60 % of
  wall time while playing). Frame rate swings 30-60 fps with the view.

## Leading hypothesis (not measured per frame)

Blood sprites, marks and gibs are many tiny separate draws. At ~67 us a
draw, an extra thousand in one frame is ~67 ms: the size of the hitches.
Each batch re-emits the default state (`d3d_eg.c` calls
`v9x_eg_3d_default_state` per chunk), and the 2 MB vertex arena drains
the GPU completely when it wraps (`v9x_eg_cp_vertex_space`), which a
burst of draws reaches sooner.

Killed: texture loading during play (too small), CPU fallback (none).

## Next, when resumed

1. In Quake 3, `cg_marks 0` and `cg_gibs 0`, then the same bots fight:
   do the hitches go? (Cheap discriminator.)
2. `r_speeds 1` or a per-frame batch count in V9XGL around a kill, to
   see the batch spike, and the vertex-arena drain count per frame.
3. Then the per-batch cost: default state once per group instead of per
   batch, the arena wrap without a full drain.
