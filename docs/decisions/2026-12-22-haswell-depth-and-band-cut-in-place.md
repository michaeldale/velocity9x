# HD 4600: draws that need cutting stay in place, and the black areas are older than the change

Date: 2026-12-22

Status: **works on one machine.** The i5-4570 (HD 4600, 8086:0412), boots
576-580, builds `79a1b2ef-dirty` (this change, before its commit). Follows
[the in-place vertices](2026-12-22-haswell-dx9-vertices-in-place-measured.md),
which left both questions open. Evidence:
[`../probe/haswell-depth-cut-2026-12-22/`](../probe/haswell-depth-cut-2026-12-22/).

## The black areas

The driver from before the in-place change (`1c123302`, boot 576) draws them
too:

- **Game test 2.** The tubs along the edge and hard-edged parts of the near
  gun are black at 0:59.90, 1:03.39 and 1:06.85. The later drivers' frames at
  matching times (0:59.97, 1:06.88, 1:06.95) show the same shapes
  (`game-test-2-old-left-new-right.png`).
- **The trolls' cave.** The flat-topped stone has a solid black side at
  0:39.41 (`troll-stone-old-driver.png`). The exact moment first reported,
  0:49.92, was not caught with the old driver.

So the in-place change did not cause them. Whether they are right is not
established: both scenes use stencil shadows, and no other card's frame was
compared.

## Why the cut is on the CPU

Haswell's clipper cannot be used on vertices already divided by w ("the
device does not support clipping when perspective divide is disabled", PRM
Vol 2b, 3DSTATE_CLIP). Handing it undivided ones would bring z back rounded,
while draws with nothing to cut and fixed-function draws keep z exactly. A
later pass that tests for an equal depth would then miss pixels.

Instead (`d3d_cut.c`) triangles the engine can draw keep the runtime's
vertices, those wholly outside go, and only the crossing ones are cut, into
new vertices after the draw's own.

## The depth cut alone was not enough

The first build cut depth only (boot 577). Draws sent back for their depth
went from 531,604 to none, but draws sent back for the guard band went from
55,083 to 313,792. A triangle that crosses the near plane is close to the
eye, so what is left of it often reaches far off the screen.

The second build cuts to the band as well. Two faults of the old path came
out on the way, by reading:

- It **drops** any triangle with a corner past +/-8192 instead of drawing
  the part on the screen (`v9x_d3d_hsw_guard`). No missing triangle was
  identified in a frame.
- It cuts an edge that runs behind the eye along the screen, where such an
  edge has no meaning. The new cut does that one in clip space.

Both remain in the old path, for the few draws that still take it.

## Results

| Check | Result |
|---|---|
| Host test | every triangle against the old path's conversion and clipper; the band against `v9x_r3d_clip_wide_floats`; corners behind the eye against a clip-space rasteriser, pixel by pixel. Swapping the strip order or removing the clip-space cut makes it fail |
| `run-checks.ps1` | passed |
| V9XD9, boot 578 | PASS, 158 rows, its depth-cut rows by pixel; 93 draws in place, none sent back by the engine |
| 3DMark03, vsync on, with grabs | completes: 1229 (boot 577, depth only), 1263 (boot 578). Recorded, not compared |

Draws in 3DMark03. The runs drew different numbers of frames, so the shares
are what to read:

| | Before (boot 574) | Depth cut (577) | Depth and band (578) |
|---|---:|---:|---:|
| in place | 1,675,979 | 1,204,262 | 1,595,093 |
| sent to the old path | 629,677 | 333,744 | 22,603 |
| share sent back | 27.3 % | 21.7 % | 1.4 % |
| reason: depth | 531,604 | 0 | 0 |
| reason: guard band | 55,083 | 313,792 | 0 |

What is left is draws too large for 2 MiB after halving and index spans past
the core's limits.

Frames were grabbed through game tests 2 and 3 and CPU test 2, with no stray
geometry seen. Game test 2's hangar lighting changes within a second, and the
old driver shows the back wall dark at 0:59.42 in one run and lit at 0:59.90
in another, so brightness is no guide between runs; the shapes match. No
pixel comparison was made.

## Not established

- What it saves in time: [nothing measurable](2026-12-22-haswell-depth-and-band-cut-profile.md),
  profiled afterwards.
- Any other DirectX 9 program on the HD 4600.
- The band cut by pixel on the card: V9XD9 has rows for depth only.
