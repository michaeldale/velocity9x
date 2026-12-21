# GCN in-place draws: no index walk, depth cut on the GPU, large draws split

Date: 2026-12-21. Machine: HP t630 (R7E Carrizo `1002:9874`, GX-420GI),
Windows 98 SE, DirectX 9.0c, boots 40-46. The driver cut that
[the frame record](2026-12-21-gcn-3dmark03-where-the-frame-goes.md)
named. In 3DMark03's shader tests the driver touched every vertex: the
index walk and depth check were 27-32 %, and draws whose depth left
[0, 1] went to the CPU path. Michael chose this cut before the vertex
shader translator. Evidence:
[`docs/probe/gcn-driver-cut-2026-12-21/`](../probe/gcn-driver-cut-2026-12-21/).

## What changed

**The range from the indices, not the walker** (`v9x_vp_fetch_draw`).
- One tight loop over the draw's indices finds the vertex range, with
  the walker's own bounds checks. A second loop copies the indices
  rebased, in their own order.
- Strips and fans go to the VGT as strips and fans (`tl_draw`'s new
  `primitive`), not rebuilt into lists. GCN makes a strip's and a fan's
  triangles with Direct3D's winding.
- This replaced two passes of the core's walker over every corner, each
  with a callback and an integer divide.
- MinIndex and NumVertices are not trusted; Direct3D calls them hints.

**The depth cut on the GPU.**
- The fetch VS exports clip coordinates: W = 1/rhw, then x, y and z
  times W.
- The PA divides by W itself (PA_CL_VTE_CNTL VTX_W0_FMT) and clips z to
  [0, W] when D3DRS_CLIPPING is on (DX_CLIP_SPACE_DEF and
  DX_LINEAR_ATTR_CLIP_ENA).
- x and y are left alone: the guard-band adjust is 8192 pixels, the
  band the caps already publish.
- The core no longer reads each vertex's z, nor draws such a draw
  itself.

**Large draws in pieces** (`v9x_d3d_ps9_pieces`).
- The fetch now says why it declines: `draw_shader9_fetch` returns a
  numbered reason, and `dx9-fetch-why` / `-eng` log the counts.
- One run showed that all 30,319 engine refusals were vertex copies over
  256 KiB, the arena's largest allocation.
- A list or strip too large for one go is now halved, at most six times,
  and each piece offered again. A strip is cut at an even triangle; a
  fan is not cut.

**The pointer probe cache keeps 8 surfaces per kind.** With one per
kind, going back to an earlier buffer probed the whole buffer again
(`IsBadReadPtr`, 3.7 % of one shader test).

## Checked

V9XD9 `/gputime` gained three checks under a ps_2_0 colour shader:
- **GtPersp:** rhw 1 to 0.25 across a quad. Red at the centre is 48 for
  an expected 51; screen-linear would be 127.
- **GtZClip:** z -0.5 to 0.5 across a quad. The left half is cut, the
  right half drawn.
- **GtLarge:** one 4,500-triangle list, 270 KB. Green at three points.

Each passed on the build before its change (the CPU path, as a control)
and on the build with it, with the same pixels. Beside those:
- V9XD9 passed all 158 rows on every build.
- The release probes passed on every install. V9XSNA reports "not run",
  as before this work.
- Host tests:
  - `v9x_vp_fetch_draw` is checked against the walker, corner for corner,
    with the GPU's strip and fan expansion, negative bases, and the
    malformed and too-large draws. A mutant that drops the base failed 4
    checks.
  - `test_tl_strip` covers the new primitives and `test_tl_clip_space`
    the clip state.
  - The fetch VS's simulator test now compares the position after the
    divide.

## Measured

3DMark03 at its defaults. Scores are recorded, not compared:

| Build | Change | Score |
|---|---|---:|
| 9384e47f | before this cut | 399 |
| db5103f4 | range from indices, native strips, GPU depth cut | 420 |
| f8d62f82 | and the probe cache, decline counts | 444 |
| 3b802d7e | and large draws in pieces | **473** |

V9XPROF, the same windows as the frame record, by cause (9384e47f, then
3b802d7e):

| Cause | Shader test A | Shader test B |
|---|---|---|
| Per-vertex walk | 27.1 → 15.6 % | 31.5 → 16.1 % |
| Arena copies | 5.4 → 7.1 % | 10.6 → 20.8 % |
| Per-draw state | 27.3 → 30.8 % | 20.8 → 24.1 % |
| Application, runtime, kernel | 32 → 37 % | 26 → 31 % |

On 3b802d7e the counters read:
- 868,731 draws in place, up from 664,539.
- 447,206 too-large attempts, each one a piece offered again.
- 141,031 pieces still too large after six halvings, drawn on the CPU.

The copies doubled in the second shader test. Some meshes' indices reach
across a whole vertex buffer, so every piece copies a large range again.

## What it means

The cut took the frame's per-vertex walk to about half and the score
from 399 to 473. It did not change the arithmetic of the frame record:
- The application, runtime and kernel are now 31-37 % of the shader
  tests.
- With all driver time gone, the shader tests could get at most about
  2.7-3.2x faster.

What is left in the driver, in order:
- **Per-draw state, 24-31 %.**
- **Copying vertices every draw, 7-21 %.** A buffer copied once and kept
  in GPU memory needs to know when the application changes it, which
  the driver does not see today. That is the plan's buffer question
  (step 1), still open.
- **The fixed-function test's per-vertex conversion, 34 % of its
  window.** Only shader draws go in place.

10x still needs vertex processing on the GPU (the HW VP plan's steps
4-6).

## Not covered

- Only the t630. The Cezanne and the Oland did not run any of this.
- No 3DMark03 frame was checked by eye.
- The game tests' windows are inferred, as in the frame record.
