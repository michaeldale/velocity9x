# Gen3 depth buffers in the DVMT pool when stolen memory is full

Date: 2026-12-07. Machine: the netbook (GMA 950, 8 MiB stolen,
10.0.1.6), boots 405 and 406. Follows
[`2026-12-07-gen3-framebuffer-alpha.md`](2026-12-07-gen3-framebuffer-alpha.md).
The investigation, including a blue screen on the way, is in
[`../issues/2026-12-07-gen3-depth-in-pool-hang.md`](../issues/2026-12-07-gen3-depth-in-pool-hang.md).
Evidence:
[`../probe/gen3-pool-depth-netbook-2026-12-07/`](../probe/gen3-pool-depth-netbook-2026-12-07/).

## What changed

The texture pool plan kept depth in stolen memory
([`../plans/intel-gen3-system-memory-textures.md`](../plans/intel-gen3-system-memory-textures.md)).
On 8 MiB, a 1024 × 576 32 bpp front, back and D24S8 depth does not fit,
which stopped 3DMark03. Now:

- `v9x_d3d_i9xx_create_depth` tries stolen memory first, as before. Only
  when that has no room does it place the Z in the pool
  (`v9x_d3d_place_block_pool`, new in `d3d_place.c`). Whatever fit before
  stays where it was measured.
- The core's depth validation resolves the offset with
  `v9x_surface_sample_offset` and bounds the footprint by its own range.
  It logs `depth-in-pool` to V9XD7.LOG when it accepts one.
- Gen3's depth bind bounds by `v9x_d3d_i9xx_range_end` (host-tested).
- The fill path's `v9x_fill_rect_valid` takes a Z buffer in the pool,
  bounded by the pool's end. Without that, a D24S8 clear was refused and
  the pool Z never cleared.
  - Gen3's blitter still refuses past stolen memory, so the CPU fills a
    pool Z through the aperture.
  - Colour fills are unchanged.
- **New exports:** `v9x_d3d_i9xx_range_end` (`d3d_i9xx_target.c`) and
  `v9x_d3d_place_block_pool` (`d3d_place.c`).
- **New V9XD9 row, PoolZ9.** A full-screen X8R8G8B8 device, one back
  buffer and D24S8 at the desktop's size, the arrangement 3DMark03 asks
  for. It draws red at z 0.5, then green behind at 0.8 (still red), then
  green in front at 0.2 (green). `/poolz:1`-`5` run it in stages.

## Measured

- **Placement.** On the committed HAL that device is out of video memory
  (DDERR_OUTOFVIDEOMEMORY). With the fallback it is made, and the core
  logs the Z at 800000h (the pool's start), pitch 1040h, 1024 × 576.
- **Gen3 reads and writes depth in pool pages.** PoolZ9 passes on the
  card: red, red, green. The stages pass one by one: made, cleared, drawn
  untested, tested, written.
- **V9XD9 and V9XD32** `Result=PASS`. The netbook stayed up after each
  run.
- **3DMark03** now draws Game Tests 1-3, then stops: "Could not create
  render target depth-stencil surface - Out of video memory". No score.

## Not covered

- **Which surface 3DMark03 could not get.** Neither the pool's room nor
  the requested shape was traced. `create_depth` places only a
  power-of-two packed row, and anything else goes to DirectDraw's stolen
  heap as before.
- **Game Test 1's picture.** Mostly white and dark grey, which looks
  wrong. Not investigated.
- **The fatal exception 0E** seen once before the fill fix. It has not
  recurred, and its cause is not shown.
- **The other Gen3 machines** (GMA 900, G31, GMA 3150).
