# GMA 950: a depth buffer of any width may go in the pool

Date: 2026-12-29. Machine: the netbook (GMA 950, 8 MiB stolen, 32 MiB pool),
Windows 98 SE, boot 532. Follows
[`2026-12-07-gen3-depth-in-pool.md`](2026-12-07-gen3-depth-in-pool.md), which
left open which surface 3DMark03 could not get.
Evidence: [`../probe/gen3-gt4-depth-2026-12-29/`](../probe/gen3-gt4-depth-2026-12-29/).

## The fault

3DMark03 stopped at Game Test 4 from 2026-12-07 on: "Could not create render
target depth-stencil surface - Out of video memory".

- Game Test 4 renders to a 640 x 480 target of its own and asks for a 32-bit
  depth buffer that size.
- Its row is 2,560 bytes. `v9x_d3d_i9xx_create_depth` placed only a row that
  is a power of two, which its padding was written for, and left any other to
  DirectDraw.
- DirectDraw puts a depth buffer in stolen memory alone. At 1024 x 576 x 32
  the front and back buffers leave too little there.
- The pool had the room: the largest surfaces of the test went in after it.

**Killed:** that the 32 MiB pool was full. Nothing was refused for room in the
run below.

## The fix

A row that is not a power of two still goes to DirectDraw while stolen memory
has room for it, so a depth buffer that worked stays where it was. The driver
asks for the block and gives it back to find out. With no room it goes in the
pool at its own row, rounded up to 64 bytes.

V9XD7.LOG now has a line for each depth buffer and render-target texture an
engine is asked for (`target-placed`, `target-left`), and for one it does not
place the largest block each heap could still give (`target-room`).

New in `d3d_place.c`: `v9x_d3d_place_room` and `v9x_d3d_place_largest`.

## Measured

The surfaces Game Test 4 asked for, from the log (offsets from the aperture's
start; the pool starts at 800000h):

| Surface | Size | At | Row |
|---|---|---|---|
| render target | 640 x 480 | 480000h, stolen | A00h |
| depth | 640 x 480 | FAF000h, pool | A00h |
| render target | 640 x 480 | 10DC000h, pool | A00h |
| render target | 256 x 256 | 5AE000h, stolen | 400h |
| depth | 256 x 256 | 5EF000h, stolen | 440h |

The second target is the first render-target texture seen in this machine's
pool from a benchmark.

On boot 532 Game Test 4 ran, then both CPU tests and the feature tests up to
the pixel shader 2.0 one, which stopped at "Unable to create volume texture".

## The next stop: L16 volumes

3DMark03 makes its last test's volumes of `D3DFMT_L16`, one 16-bit luminance
(as [Haswell](2026-12-11-haswell-3dmark03.md) and the R7 250 needed). Gen3 has
it as `MT_16BIT_L16`, 8 in the map's type field (Mesa's `i915_reg.h`). It is
classified, let through the stream checker and offered from DDI 8.

V9XD9's `Volume9L16`, skipped before, passes on the netbook (boot 533): the
four slices read 000000h, 404040h, 808080h and C0C0C0h exactly.

## 3DMark03 to a score

Boot 533, 1024 x 576 x 32, `VSync=2`, no network traffic during the run:
**51 3DMarks**, the first score on Gen3. Recorded, not judged.

| Test | Result |
|---|---|
| Game Tests 1 to 4 | 1.1, 0.3, 0.3, 0.5 fps |
| CPU Tests 1 and 2 | 2.8, 1.4 fps |
| Fill rate, single texturing | N/A |
| Fill rate, multi-texturing | 35.7 MTexels/s |
| Vertex Shader, Pixel Shader 2.0, Ragtroll | 0.9, 0.9, 0.1 fps |

Why the single-texturing fill rate is N/A was not looked into. One Game Test 4
screenshot shows trees, grass and rocks right and the sky and stream black;
it has no status bar, so it may be an unfinished frame.

## Not covered

- No host test of the placement: it calls DirectDraw's own allocator. The
  L16 classification is host-tested.
- The other Gen3 machines take the same code; none has run it.
