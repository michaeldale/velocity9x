# The software renderer: small triangles on several cores

Status: stopped at step 2, 2026-12-29. On the i5-4570 the batches this is for
take 6.5 % of 3DMark 2000's time, under the 10 % set below; a pixel costs about
1,900 cycles there whatever the triangle's size
([record](../decisions/2026-12-29-software-batches-on-the-i5-4570.md)). Step 1,
the queue's logic and host tests, is done and not in the HAL. A game of small
triangles was not measured and could reopen it. Drawing in system memory comes
first ([plan](software-d3d-in-system-memory.md)): it is 11 times as fast a pixel
([record](../decisions/2026-12-29-software-renderer-waits-for-video-memory.md)),
and once pixels are cheap, set-up and waiting may matter as assumed here. In a
copied mode small batches are 15.5 % of the time, over the bar
([record](../decisions/2026-12-29-copied-modes-software-3d-ten-times.md)).

Follows Part 4 of [`w9xsmp-review-improvements.md`](w9xsmp-review-improvements.md)
and the first trial,
[2026-12-29-software-rows-on-four-cores](../decisions/2026-12-29-software-rows-on-four-cores.md).

## The problem

The trial shares the rows of one batch and waits at its end. Fills ran about
four times as fast on the i5-4570; triangles of 64 pixels and less gained
nothing, because they are kept on one core. In the one 3DMark 2000 run with
counts, which stopped after about 24 seconds, 3,472 of 6,946 batches stayed on
one core, and the shared ones held 28 triangles on average.

Two costs keep them there:

1. **The wait at the end of every batch.** Each change of state is a batch.
2. **Every core sets up every triangle.** With interleaved rows a core checks
   the state, prepares the sampler and walks the edges of a triangle to draw a
   quarter of its rows, perhaps one. Removing the wait alone would not help
   this.

## The design

- **One queue across batches.** A triangle carries the number of its state. A
  change of state takes a new slot of 32 instead of a wait.
- **Whole bands of 16 rows.** Band `row / 16` belongs to core `band % cores`. A
  core passes over a triangle that touches none of its bands before any set-up.
  A band is drawn through the rasterizer's clip rectangle, so `d3d_raster.c`
  does not change.
- **The picture is fixed.** One core owns a row for as long as anything is
  queued, and takes the triangles in order. So blending and depth come out the
  same with any number of cores.
- **Core 0 is one of the cores.** It owns bands, and is also the only one that
  adds work. It draws its own when the queue is full and when it must wait.

### What may be queued together

`v9x_soft_queue_admit` keeps the surfaces written and read since the queue was
last empty, and answers before anything changes:

| Case | Answer |
|---|---|
| Other state or texture, same target and depth | joins |
| It samples a surface that queued draws write | finish the queue first |
| It draws into a surface that queued draws sample | finish the queue first |
| It draws into the same memory from another start or pitch | finish the queue first: a cell would change cores |
| It samples what it draws into itself | finish, then draw it on one core |
| State the rasterizer refuses | refused, nothing queued |

The trial's row sharing does not check the self-sampling case. With several
cores its result there depends on their timing.

### When the queue must be finished

**Stage A: at the end of each call from Windows.** The queue lives inside one
`DrawPrimitives2` call, which can hold many batches. Nothing outlives the call,
so Lock, Flip and the rest see a finished picture, as now. Within a call these
must finish it first:

- a clear, which goes through `v9x_hal_color_fill`, `v9x_hal_depth_fill` and
  `v9x_hal_depth_stencil_fill`, or the CPU part of `V9xD3dClear2`;
- a texture copy (`v9x_d3d_ddi7_texblt`, the volume copy, the DirectX 9 copies);
- a draw the queue cannot take: a texture in system memory, or OpenGL's, which
  the workers cannot reach.

**Stage B: across calls.** Only if stage A shows that waiting at the end of the
call is what limits it. `v9x_render_drain` is the natural place, and Lock, the
CPU blits, surface and context destruction already call it. It answers DONE at
once with no 2D engine and ABANDONED with an unready one, so the queue has to be
finished ahead of both. These do not reach it today, found by reading:

| Entry | Why it matters |
|---|---|
| Hardware copy and fills in `v9x_srccopy_body`, `v9x_colorfill_body`, `v9x_depthfill_cells` | the chip would copy or clear under the CPU's drawing |
| `v9x_flip_body` when the flip is queued or the engine shows the page | the page would show unfinished |
| `V9xHalFlipToGDISurface`, `V9xHalSetExclusiveMode` | they wait for the 2D engine only |
| `V9xHalGetBltStatus` | it would answer "done" |
| `DriverInit` | drains Gen3 only; the memory is about to change use |

Two more rules for stage B. A draw into the page GDI may draw on is finished
before the call returns, as `v9x_blt_settle_on_screen` does for blits. And core
0 owes no rows when a call returns, since nothing says it will be called again.

## What this PC says about bands

Four cores played one after another, the slowest one's time; 640x480,
bilinear texture, depth written, triangles spread evenly
([evidence](../probe/soft-queue-bands-2026-12-29/)):

| Pixels a triangle | Rows, as in the trial | Bands of 16 |
|---|---|---|
| 8 | 1.6x | 3.4x |
| 16 | 1.9x | 3.4x |
| 64 | 2.4x | 3.5x |
| 256 | 3.0x | 3.8x |
| 16,384 | 3.9x | 4.0x |

These are ceilings, not forecasts. They leave out handing over, waiting, video
memory and the driver's own work per triangle, on a modern development PC. An
object that lies within one band is one core's work, which even spreading hides.
Bands of 4 rows gave 2.9x at 8 pixels; bands of 32 were no better than 16, and
64 fell to about 3.1x at 1,024 and 4,096 pixels. The 8-row run did not start and was
not repeated.

## Steps

1. **Queue and host tests.** Done 2026-12-29: `d3d_soft_queue.c`. Random draws
   on 2, 3, 4 and 8 cores, among them surfaces drawn and then sampled, leave the
   bytes of drawing in order. The cores are played one step at a time, so this
   proves the order of the work and not how real cores see memory.
2. **Measure before wiring it in**, on the i5-4570, everything on one core: how
   many batches and triangles a `DrawPrimitives2` call holds, their sizes, and
   the share of a frame spent in batches kept on one core. 3DMark 2000 and one
   game. *Stop if* that share is under 10 %. If most calls hold one or two
   batches, stage A cannot help and stage B has to be decided on first.
   Prepared 2026-12-29: `V9X_SOFT_CENSUS=1` builds a HAL with the counters, which
   needs no VelocityCore and writes `C:\V9XDIAG\V9XSOFTQ.INI` every ten seconds.
   A normal build has none of it.
   [`run.ps1`](../probe/soft-queue-census-4570/run.ps1) saves the PC's files, runs
   it and puts them back; `read.py` beside it does the sums. It also separates the
   time spent making vertices, which stays on core 0 and bounds the gain.
   `d3d_soft.c`, where that happens, is compiled without optimisation today.
3. **Stage A in the HAL**, in place of the row sharing in `d3d_soft_rows.c`,
   keeping its opening, closing and loss handling. Still built only with
   `V9X_VELOCITYCORE_ROOT`. The gate: the DB3D frames that repeat on one core
   stay identical, `TriSize.16` and `.64` gain, and fills lose nothing.
4. **Stage B**, on step 3's numbers, with each entry above fenced and tested.

Open for step 3:

- Handing over cost about 1,700 cycles a triangle on the Atom. Waking the
  workers once for several triangles should lower that; the number to wait for
  has to be measured.
- The worker that VelocityCore keeps for jobs joins per batch today. In a queue
  it can only join while the queue is empty, because joining changes who owns a
  band.
- A worker lost in the middle of a blended triangle still means that one
  triangle's finished rows are blended twice, as in the trial.
