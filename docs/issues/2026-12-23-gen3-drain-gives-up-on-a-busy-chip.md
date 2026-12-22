# GMA 950: the driver gives up on the chip twice in each 3DMark03 run

Opened 2026-12-23. Machine: the netbook (945GSE / GMA 950, Atom N280),
Windows 98 SE, 3DMark03 at 1024 x 576 x 32, `VSync=2`.
Evidence:
[`../probe/gen3-dx9-vertex-buffers-netbook-2026-12-22/`](../probe/gen3-dx9-vertex-buffers-netbook-2026-12-22/),
`3dmark03-counters-boot*.ini`.

## Measured

| Boot | V9XHAL.DLL | `BreadcrumbAbandoned` |
|---|---|---:|
| 496 | `a0cd639b`, DirectX 9 draws from the vertex buffer | 2 |
| 498 | the code of `9a41105c`, the same with its fix | 2 |
| 501 | `f2869584-dirty`, DirectX 9 draws from the CPU's vertices | 2 |

- On boot 501 the count was 0 after the probes and before 3DMark03.
- It is not from DirectX 9 draws in the vertex buffer: the old driver does it
  as often.
- `v9x_d3d_i9xx_render_drain` gives up on a sequence after
  `V9X_I9XX_DRAIN_ABANDON_POLLS`, 4,000,000 polls. 20,000 polls took 5.3
  million cycles on boots 498 and 501, 266 a poll, so the limit is about
  0.64 s at 1.66 GHz. Its comment says "seconds".
- Game Test 3 had drawn 19 frames in 57 s on boot 495, about 3 s each.

## What it costs

The status page is marked failed until the next session. Until then every
submit waits on the ring's head alone and there is no vertex arena: 1,080
DirectX 9 draws went to the CPU path for it on boot 498.
`V9X_RENDER_DRAIN_ABANDONED` also lets a waiting caller go on without the
chip having finished.

## Likely cause, not proved

The limit counts polls of one sequence, whether or not the chip is getting
closer to it. Every batch stores its own sequence, so progress can be seen.
`d3d_g4.c` describes the shared drain as giving up "without progress", which
is not what it does. A chip that is busy with a long frame and one that has
stopped look the same to it.

No capture shows the page still advancing when it gave up; that is what
would prove it.

## Next

Start the count again whenever the stored sequence has moved, so that only a
chip making no progress is given up on, and count how often that saved one.
The drain is shared with Gen4 (`v9x_d3d_g4_drain_all`).
