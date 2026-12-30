# Four cores on today's software renderer: Half-Life 30 to 56 fps, and 65 with smaller batches shared

2026-12-30, i5-4570 on the `vbe` package, 1024x768x16, VelocityCore 0.1.3. The HAL is
`501eff519` built with `V9X_VELOCITYCORE_ROOT`; one core is the same file with
`VelocityCore=0`. Evidence:
[vbe-four-cores-2026-12-30](../probe/vbe-four-cores-2026-12-30/).

The [first four-core runs](2026-12-29-software-rows-on-four-cores.md) drew in video memory
and never on this package. Since then drawing moved to system memory and gained every
blend, fog, specular, perspective and mip levels.

## Measured

Half-Life is mwd5 in a 400x300 window; the first run after starting the game is slower and
is left out. 3DMark 2000 is flips a second from the driver's count over two 12-second
stretches of its first scene, two runs each.

| | Boot | Half-Life, fps | 3DMark 2000 |
|---|---|---|---|
| One core | 707 | 30.1, 30.1 | 3.9 to 4.0, then 2.8 |
| Four cores | 706 | 56.2, 56.3 | 12.0 to 12.2, then 7.2 to 7.4 |
| Four, batches from 300 pixels, 64 a triangle | 708 | 59.1, 59.4 | not run |
| Four, from 100 pixels, 16 a triangle | 708 | 64.7, 65.0 | 12.6 to 12.8, then 7.8 to 7.9 |
| Four, every batch | 708 | 63.9, 65.2 | not run |

- Half-Life is 1.9 times as fast on four cores as they stand and 2.2 with smaller batches
  shared; 3DMark 3.1 and 2.6 times, then 3.2 and 2.8. The scenes may not match at equal
  times, as before.
- **What holds Half-Life back is small batches.** At the present bar (1,000 pixels, 128 a
  triangle) one session shared 19,298 batches and kept 1,532,390 on one core. The bar was
  measured on the netbook's one hyperthread, for memory eleven times as slow.
- No worker failed and no batch was out of a worker's reach (`Lost=0`, `Unreachable=0`).
- **The settings are read when a program opens Direct3D**, so these can be changed without a
  restart. The counts show they were.
- With four cores, 71 % of core 0's time in the demo is still in the rasterizer and 9 % in
  what the profile lists as `d3d_zfixed`. That name takes in the unlisted functions placed
  after it, which are probably `d3d_soft.c`'s conversion of vertices; not checked.

**Pictures.** Half-Life's frozen spawn view differs between one core and four in 5,281 of
119,200 pixels, and between two one-core runs in 5,994, on the same flickering-lit walls and
by as little. So the game does not repeat exactly, and this shows no fault without proving
there is none. The host tests hold one to four strides to the same picture.

## What this changes

- [The batch queue](../plans/software-d3d-batch-queue.md) was stopped because small batches
  were too little of the time. Lowering the bar gets Half-Life from 56 to 65 without it.
  What the queue would add beyond that was not measured.
- VelocityCore is still in no package. A normal build has none of this.

## Not done

- The bar was not changed in the code. 100 pixels and 16 a triangle is the best tried here;
  on the netbook, triangles that small ran slower when shared (2026-12-18).
- No game was played. Ballance and OpenGL were not run on four cores.
- Only this PC was measured.

VelocityCore was removed and the PC put back; its files match (boot 709).
