# GCN: transformed vertices fetched in place, on the t630

Date: 2026-12-21. Machine: HP t630 (R7E Carrizo `1002:9874`), Windows 98
SE, DirectX 9.0c, boots 32 and 33, branch `gcn-fetch-wire` builds
108119bc and 8a7d763a. 8a7d763a is 108119bc plus the counters' own log
allowance; both are squashed into the step 3 commit on main. Step 3 of
[`ati-gcn-hardware-vertex-processing.md`](../plans/ati-gcn-hardware-vertex-processing.md).
Evidence:
[`docs/probe/gcn-hwvp-step3-wired-2026-12-21/`](../probe/gcn-hwvp-step3-wired-2026-12-21/).

## What changed

A DDI 9 draw under a PS 2.0/3.0 shader is now offered to the engine with
its vertices as the runtime left them, before the core builds a wide
vertex per corner (`v9x_d3d_ps9_fetch`, `d3d_core.c`).

**The core takes it only where its own path would draw the same
triangles:**
- no table fog;
- no viewport smaller than the target;
- under the depth cut, every vertex the draw reads already on
  0 <= z <= 1 (one compare a vertex);
- a triangle list, strip or fan.

`v9x_vp_fetch_draw` runs the core's own walker to find the vertices
used and, unless the draw is a plain list, writes rebased 16-bit indices
in the walker's corner order. Its tests compare against the walker,
corner for corner, for lists, strips, fans, indexed and 32-bit indexed
draws.

**The engine** (`v9x_d3d_vi_draw_shader9_fetch`, GFX8 and GFX9; a new
appended `draw_shader9_fetch` entry):
- shares the PS, constants, samplers and state with the wide-vertex path
  (`v9x_d3d_vi_ps9_prepare`, split out of `v9x_d3d_vi_draw_shader9`);
- copies the vertices into the arena once, with no conversion, never
  reading past their last byte;
- builds a V# per fetched quad from `vi_fetch.c`, with records in bytes
  on GFX8 and vertices on GFX9;
- uses the fetch VS, built once per plan and kept;
- draws auto-indexed or from the rebased indices.

`vi_3d.c` gains a table mode: two user SGPRs and the VS's SGPR count,
with a stream test. Anything the engine declines goes the CPU way, with
nothing submitted.

## Measured

**Boot 32** (108119bc): the release probes pass, V9XD9 `Result=PASS`
with 158 rows passing, and 3DMark03 ran to **274**. V9XD9's own
`dx9-fetch` count was 92 draws in place, 2 declined, 1 left to the CPU
for its z. V9XD9 compares the pixels of its shader rows, so those 92
in-place draws drew what the CPU path draws. 3DMark03's counts were not
kept: V9XD9 had used the boot's 1,000 log lines.

**Boot 33** (8a7d763a, with the counts' own allowance): 3DMark03 alone ran
to **277**. Its running totals:

| | Draws |
|---|---:|
| In place | 112,599 |
| Declined (plan, split or engine) | 5,640 |
| Left to the CPU for a z off [0, 1] | 33,189 |

The scores are recorded, not compared. Unprofiled runs read 287 on
2026-12-20's build and 239 on the step 2 build earlier today. Nothing
was rerun.

## Not covered

- **No 3DMark03 frame was seen.** The run is full screen, the agent's
  screenshots show only the desktop, and no frame was grabbed. That the
  in-place draws are right in 3DMark03 rests on V9XD9's pixel rows.
- **Why 5,640 draws were declined** is not split by reason: vertex
  bytes past 256 KiB, a span past 65,536 vertices, an engine refusal, or
  a plan refusal.
- **33,189 draws had a z off [0, 1] and went the CPU way.** That is the
  measured cost of keeping the depth cut exact without GPU clipping (the
  plan's step 5).
- The Cezanne (GFX9) has the entry and was not run.

## Correction (later on 2026-12-21)

Indexed in-place draws (strips, fans, indexed lists) drew nothing on
the builds measured here: the fetch draw never set the index buffer's
high address. Its 3DMark03 scores and in-place counts are of a driver
missing those draws. V9XD9 passed because its shader rows are lists. Found
and fixed in [the GPU-side record](2026-12-21-gcn-gpu-side-measured.md).
