# GMA 950 draws indexed calls from a vertex buffer: probes pass, less driver time

Date: 2026-12-22

Status: **measured on one machine**, the netbook (945GSE / GMA 950).
Step 5 of [the vertex buffer plan](../plans/gen3-vertex-buffers.md).
Evidence: [`../probe/gen3-vertex-buffers-netbook-2026-12-22/`](../probe/gen3-vertex-buffers-netbook-2026-12-22/).

| Boot | Driver |
|---|---|
| 492, 493 | whole intel-gma set built `3e36f928-dirty`, the code committed as `f2869584` |
| 494 | the same with V9XHAL.DLL built `f2869584-dirty`: the flat shading change below |

Boots 493 and 494 ran with `VSync=1`; the machine is back at 2.

## Probes

- The release-check set exits 0, seven of seven. V9XD32 passes at DDI 5, 6
  and 7. Its indexed rows (T9, T11, T13) name the engine's path, where
  1.10.0 named the core's list path.
- V9XDDP completes.
- V9XD9 reads the same line for line as on `45829815`: `Result=FAIL` with
  the seven rows already
  [on record](2026-12-22-gen3-render-target-in-the-pool-netbook.md).
- On boot 494 V9XD32, V9XDDP and V9XD9 gave the same results again; only
  addresses and timings differ.

## 3DMark 2001 SE

A six-minute window under V9XPROF, against the same window on main
`7de5299d` ([step 0](2026-12-22-gen3-vertex-fetch-indices-and-cull-work.md)).
Both profiles are grouped here by source file, a different grouping from
the 31.6 % in the step 0 record:

| Share of the main thread | Before | After |
|---|---:|---:|
| V9XHAL.DLL | 56.4 % | 48.3 % |
| building, checking, copying and decoding triangles | 26.0 % | 17.5 % |
| `d3d_dp2`, unpacking the program's vertices | 8.9 % | 8.3 % |
| waiting for the ring, the GPU or the display | 18.7 % | 19.3 % |

The triangle row is `d3d_core`, `d3d_i9xx` less its drain and ring wait,
the `r3d_` files, and `i9xx_vbuf`, `_vertex`, `_multitex`, `_float` and
`_3d_decode`.

881,058 batches, none refused. 721,150 indexed calls went whole; 19,193
(2.6 %) went back to the list path for a vertex past the guard band or a
smaller viewport. No ring timeout, no abandoned sequence.

Whether more frames were drawn is not known: the earlier run's V9XTRACE
was of another ABI and read no counters.

A full run then completed at **1304**, not at default settings (640x480,
low detail), with ten frames grabbed on the way. No batch was refused.
The frames (`3dmark-frames.png`) show no missing or wrong geometry. The
first is black, taken for a scene fade.

## Half-Life: flat shading kept five calls in six off the new path

The first Half-Life run drew correctly, but 815,302 of its 980,816 indexed
calls were declined for state. `draw_indexed` declines state for two
reasons, flat shading and a texture pair with no program, and
`TwoUnitBatches` did not move. So it was flat shading: a flat triangle
takes its first vertex's colour, and a shared vertex has only its own.

When every vertex of the call has one colour and one specular, flat and
Gouraud are the same picture. `d3d_core.c` now describes such a call as
Gouraud. A call with mixed colours still goes to the list path.

`timedemo mwd5`, 640 x 480 in a window, twice in one session:

| | Boot 493 | Boot 494, with the change |
|---|---:|---:|
| First pass | 53.4 fps | 47.7 fps |
| Second pass | 56.1 fps | 60.4 fps |
| Indexed calls declined for state | 1,630,920 | 0 |

One session each. The first pass on boot 494 followed a restart, that on
boot 493 did not, so the first passes do not compare. The second passes
suggest a gain; one pair does not establish its size. Frames after the
change (`half-life-frames.png`) look right.

The change is in the core, so it also reaches the HD 4600, whose engine
declined flat calls the same way. The Rage 128 already took them whole, in
its own flat mode; its one-colour calls now go as Gouraud. It has not run on
either.

## Decided

- **Calls that cross the band are not split.** They are 2.6 % of 3DMark
  2001 SE's and 1,006 of 1,871,452 of Half-Life's.
- **No minimum size for a buffered draw.** Half-Life's calls are small and
  its second pass did not slow down.

## Not covered

- An indexed call with a small viewport: the
  [viewport fix](../issues/2026-12-22-indexed-draws-ignore-a-small-viewport.md)
  has no probe row and was not seen to act.
- A probe row for flat indexed draws, with one colour or several.
- The GMA 900, 3100 and 3150 (step 7), and DirectX 9 shader draws (step 6).
