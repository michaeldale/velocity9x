# Intel Gen3: render-target textures in the texture pool

Date: 2026-12-22. Status: decisions taken 2026-12-22 (Michael took the
three proposed defaults: stolen first, render-target textures only,
netbook first with the stop rule). Phases 1-2 done the same day, gates
green, not run on any machine:

- `src/common/surface_range.c`, `v9x_surface_range_fits`, test-first
  (`tests/host/test_surface_range.c` failed six checks against a stub,
  then passed).
- `V9X_D3D_ENGINE_LIMITS.pool_targets`, set by Gen3 alone.
- The core resolves a non-scanout target with `v9x_d3d_target_offset`
  and bounds it with the range check.
- Gen3's two target binds use `v9x_d3d_i9xx_target_limit`
  (`v9x_d3d_i9xx_range_end`).
- `v9x_d3d_i9xx_create_texture` falls back to the pool for a
  `TEXTURE | 3DDEVICE` surface.
- Diagnostics `TargetPoolPlaced`, `TargetPoolRefused` and
  `TargetPoolBound` in V9XTRACE; V9XD7.LOG logs `target-in-pool`.

Piece 4 needed no code. The DX8 clear runs the CPU clear through the
aperture when the engine fill refuses, and a DirectDraw colour-fill blit
to a pool surface returns NOTHANDLED to the emulation. Piece 5 is
unchanged as planned: the Gen3 stream decoder matches the stream to the
validated target and has no stolen bound. The diagnostics struct grew,
so the whole driver set deploys together.

Phase 3's tool is written: V9XD9 row PoolRT9, run only as `/poolrt:N`
and not yet part of the default run. It uses a full-screen X8R8G8B8 device
at the desktop's size with no depth buffer. 40 render-target textures of
256 x 256 fill stolen memory (`PoolRT9Fillers`), then a 256 x 256
X8R8G8B8 render-target texture is made, which can then only go in the
pool. The stages:

1. Made and released.
2. Set as the target and cleared blue.
3. A red square drawn over its top-left quarter.
4. The whole row: sampled onto the back buffer with point filtering. It
   expects red at (8, 16) and blue at (56, 16) and (8, 48).

**Phase 3, PoolRT9 part: PASS on the netbook, 2026-12-22** (`45829815`,
boot 486, no hang;
[record](../decisions/2026-12-22-gen3-render-target-in-the-pool-netbook.md)).
Stages 2 and 3 never reach the driver, because nothing flushes the
runtime's buffer before release; stage 4 is the test.

**Phase 4: Tom's GMA 900 runs 3DMark 2001 SE at 1024x768x32 to a score**
(268, every test a number, 323 targets in the pool, none refused;
2026-12-22,
[record](../issues/2026-12-22-gma900-pool-refused-after-warm-restart.md)).
Picture correctness is not checked, and 89 refused draws and 28 refused
clears are not traced. Still owed from
phase 3: 3DMark 2001 SE at 1024 x 576 x 32 and 3DMark03 on the netbook,
and PoolRT9 joining the default V9XD9 run.

## Why

The Gen3 texture pool ([plan](intel-gen3-system-memory-textures.md)) took
textures only; "render targets, depth or the ring in system memory" were
out of scope. Depth has since gone in as a fallback
([record](../issues/2026-12-07-gen3-depth-in-pool-hang.md)): stolen memory
first, the pool when stolen has no room. Render targets have not.

With 8 MiB stolen, 32 bpp at a large mode leaves no room for a render
target beside the front and back buffers:

| Machine | Mode | What stops |
|---|---|---|
| Tom's GMA 900 (`M-NGMX0T`), `5961f989`, pool mapped | 1024x768x32 | 3DMark 2001 SE: `P_D3D::allocateMap - CreateTexture ( for a rendertarget) failed : D3DERR_OUTOFVIDEOMEMORY` ([record](../issues/2026-12-22-gma900-pool-refused-after-warm-restart.md)) |
| Acer NAV50, GMA 3150, pool mapped | above 640x480x16 | 3DMark 2001 SE: out of video memory after "Insert Disk 2" ([record](../issues/2026-12-17-gma3150-texture-pool-refused-junk-gtt.md)); which surface was not logged |
| Netbook, GMA 950, pool Z | 1024x576x32 | 3DMark03: "Could not create render target depth-stencil surface" after GT3 (same depth record); not traced |

On the GMA 900 at 1024x768x32 the front and back buffers take 6 MiB of a
6.1 MiB stolen heap. Every render-to-texture effect in 3DMark 2001 SE needs
a target that cannot be placed.

## What is already proven

- The GPU writes into pool pages through the render cache: a D24S8 Z
  buffer in the pool passes V9XD9 PoolZ9 stages 1-5 (writes included) on
  the netbook, and 3DMark03 Game Tests 1-3 drew with it.
- It samples pool pages: every pool texture since Phase 3.
- CPU access to pool pages goes through the aperture, as for stolen memory.

A colour target is the same memory written by the same cache. What is new
is the driver's paths that still treat "target" as "in stolen memory".

## What changes

Render-target **textures** only (`DDSCAPS_TEXTURE | DDSCAPS_3DDEVICE`).
The primary, back buffers and flip chain stay in stolen memory: the panel
scans them out, and nothing here is measured for scanout from the pool.

1. **Placement (`d3d_place.c`, `d3d_i9xx.c`).** A render-target texture
   tries stolen memory first, then the pool, as `v9x_d3d_i9xx_create_depth`
   does. `v9x_d3d_place_pool_wanted` keeps saying no to targets; the
   fallback is an explicit second call (`v9x_d3d_place_block_pool`), so
   ordinary textures keep pool-first and targets keep stolen-first.
   Heap 1's DirectDraw caps restriction is unchanged: the HAL places these
   itself, as it does pool Z.
2. **Target resolution (`d3d_core.c`).** The core takes a target's offset
   with `v9x_surface_offset`, which ends at `fb.vram_bytes`, so a pool
   target resolves to "none" and nothing is drawn. A target helper that
   accepts the pool **only for an engine that opts in** (Gen3); VMware also
   has a pool below the frame buffer and must not start accepting targets
   there by accident.
3. **Gen3 target bind (`d3d_i9xx.c`).** Both draw paths call
   `v9x_d3d_i9xx_bind_target_at(..., fb.vram_bytes, ...)`. They bound by
   `v9x_d3d_i9xx_range_end` instead, the host-tested helper the depth bind
   already uses. A footprint may not run from stolen memory into the pool.
4. **Colour clear (`ddhal_core.c`).** `v9x_fill_rect_valid` accepts a pool
   Z already; it accepts a pool colour target the same way. Gen3's blitter
   stays stolen-only (`v9x_i9xx_blt_extent`), so a pool target is cleared
   by the CPU fill through the aperture, as pool Z is. Check first that the
   colour clear has that fallback; the D24S8 clear did not, and its refusal
   was the cause of the pool-Z failure on 2026-12-07.
5. **Blits and Lock.** A blit with a pool surface at either end is declined
   by the Gen3 blitter and falls to DirectDraw's emulation through the
   aperture. That is slower but correct. Lock is already an aperture
   address. Neither changes unless a measured app spends its time there.
6. **Diagnostics.** A counter for render-target textures placed in the
   pool, and one for those refused for room. These show in V9XTRACE
   whether 3DMark's failures were all targets.

The pieces in 2-4 cross the core/engine boundary; read
`docs/specifications/win9x-driver-boundaries.md` before cutting them.

## Phases

1. **Host-side policy, test first.** The opt-in target resolution and the
   target range check as pure functions, with failing tests first: a pool
   target accepted only with the opt-in, a footprint that crosses from
   stolen into the pool refused, a target past the pool's end refused.
2. **The code, whole, before any hardware run** (pieces 1-6). Gates:
   `check-tree`, `build-host`, `run-checks`.
3. **Netbook (GMA 950), operator present.** A V9XD9 row in PoolZ9's shape,
   staged with `/poolrt:N`: fill stolen memory so the target cannot go
   there, then (1) create and release, (2) clear, (3) draw into it, (4)
   sample it onto the back buffer and read back exactly. Then V9XD32,
   3DMark 2001 SE at 1024x576x32 and 3DMark03, the latter watched for GT1's
   white sky, which pool Z showed and nobody explained. Stop rule as in the
   pool's errata-gate decision: a hang or fatal exception stops the series
   until it is understood.
4. **Tom's GMA 900.** 3DMark 2001 SE at 1024x768x32, the run that fails
   today, to its score or to the next refusal with the counters.
5. **The other BAR3 parts** by the same-design rule, one record each where
   a machine is reachable (GMA 3150 via the issue 73 reporter, the G31).

## Decisions (Michael)

1. **Order.** Proposed: stolen first, pool on no room, as Z. Pool-first for
   targets would leave stolen memory for scanout surfaces, but it moves
   every measured target off the path it has always run on.
2. **Scope.** Proposed: render-target textures only. Plain render-target
   surfaces (DX8 `CreateRenderTarget`, offscreen `3DDEVICE` surfaces) only
   if a measured application needs them.
3. **Gate.** Proposed: netbook first with the stop rule, then the GMA 900,
   as pool Z went. The alternative is all BAR3 parts at once on the
   strength of pool Z.

## Not in scope

- Primary, back buffers or the flip chain in the pool (scanout).
- The GM965 and Gen4 (`d3d_g4.c`): a different HAL and its own measured
  pool; a plan of its own if needed.
- Gen3's blitter reaching the pool.
- Why the BIOS on `M-NGMX0T` once left the GTT unrefreshed across a
  restart.
