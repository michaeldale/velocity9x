# GMA 950 draws DirectX 9 shader calls from the vertex buffer

Date: 2026-12-22

Status: **measured on one machine**, the netbook (945GSE / GMA 950).
Step 6 of [the vertex buffer plan](../plans/gen3-vertex-buffers.md).
Evidence: [`../probe/gen3-dx9-vertex-buffers-netbook-2026-12-22/`](../probe/gen3-dx9-vertex-buffers-netbook-2026-12-22/).

| Boot | V9XHAL.DLL, over the `3e36f928-dirty` intel-gma set |
|---|---|
| 495 | `f2869584-dirty`: DirectX 9 draws from the CPU's 48-float vertices |
| 496 | `a0cd639b`: from the arena |
| 497 | `a0cd639b` with its position refusals split by cause; not committed |
| 498 | the code of `9a41105c`: the fix below |

All with `VSync=2`, 3DMark03 at 1024 x 576 x 32.

## Probes

On boots 496 and 498 V9XD32 passes at DDI 5, 6 and 7, V9XDDP completes, and
V9XD9 fails the same seven rows as
[on record](2026-12-22-gen3-render-target-in-the-pool-netbook.md). V9XD9 has
27 draws from the arena and two declined: one the core cannot split, one for
a vertex.

## 3DMark03

It draws Game Tests 1 to 3 and stops at Game Test 4, "Could not create
render target depth-stencil surface - Out of video memory", on every boot,
as [since 2026-12-07](2026-12-07-gen3-depth-in-pool.md). So there is no
score, and it gives no frame rates either.

| | Boot 495 | Boot 496 | Boot 498 |
|---|---:|---:|---:|
| Drawn from the arena | 0 | 47,775 | 65,918 |
| Sent back to the CPU path | - | 20,267 | 2,132 |
| of those, for a vertex position | - | 18,918 | 1 |
| no arena | - | 410 | 1,080 |
| state | - | 6 | 126 |
| Too large, halved and tried again | - | 8,332 | 8,421 |
| Triangles, Game Test 1 | 1,861,594 | 3,500,391 | 3,598,466 |
| Triangles, Game Tests 1-3 | 5,760,237 | 8,613,530 | 8,651,305 |

Counts for 496 and 498 include V9XD9's 27 draws, two declines and one
position refusal. The sent back row also holds draws the core could not
split.

The game tests seem to run for a set time, so more triangles should mean more
frames. That is a reading, not a frame rate: the two paths count triangles
at different places, and nobody has checked that they agree on one frame.

## What the first run got wrong

Boot 496 declined 18,918 draws for a position, though the CPU path dropped 4
triangles in the whole run. Boot 497 split the reason over Game Test 1:

| Cause | Draws |
|---|---:|
| Depth outside [0, 1], at the first copy | 1,891 |
| Any stop in the copy after a band cut | 1,794 |
| Bad rhw at the first copy | 0 |
| x or y not finite in a triangle | 0 |

Gen3 does not claim depth clipping for DirectX 9, so the runtime clips the
draw itself. The reading that fits is that it leaves the vertices it cut
away in the range, with no index naming them. The copy judged every vertex
in the range; the CPU path only looks at named ones.

`9a41105c` writes such a vertex as a point at the origin and checks that the
draw's list names none. With it, no 3DMark03 draw was declined for a
position, which also shows that no triangle did name one.

## Not explained

- **The driver gave up waiting for the chip twice** in each 3DMark03 run
  (`BreadcrumbAbandoned=2` on 496 and 498). It then does without the status
  page, and so without the arena, until the next session: the "no arena"
  rows. Not from this change: on 2026-12-23 the boot 495 HAL, run again
  with counters (boot 501), did it twice too. The limit is about 0.64 s,
  shorter than a frame here. Fixed the same day; the next run gave up on
  none and lost no draw to it:
  [issue](../issues/2026-12-23-gen3-drain-gives-up-on-a-busy-chip.md).
- **Game Tests 2 and 3 have large white areas**, on boot 495 as well, so not
  from this change:
  [issue](../issues/2026-12-22-gen3-3dmark03-white-areas.md).
- The 126 state refusals. With the wait fixed there were 4.

## Not covered

- GMA 900, 3100 and 3150 (step 7).
- A fogged 2.0 shader on hardware: `Ps11Fogged=0` in these runs. Fog through
  the 2.0 builder is host-tested only.
- Any DirectX 9 game, and frames compared one for one with boot 495: the
  screenshots fall at different moments.
