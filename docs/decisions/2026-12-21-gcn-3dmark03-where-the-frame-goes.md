# GCN, 3DMark03 on the t630: what holds the frame, and what a 10x needs

Date: 2026-12-21. Machine: HP t630 (R7E Carrizo `1002:9874`, GX-420GI),
Windows 98 SE, DirectX 9.0c, boot 39, build 9384e47f (the code of main
d5de6b2b). Follows the two per-draw cuts
([first](2026-12-21-gcn-per-draw-cost.md),
[second](2026-12-21-gcn-state-and-constants.md)). They took a draw's CPU
cost down by about 40 % and left 3DMark03 at 399. A native driver on this
class of GPU scores about 20,000
([GPU-side record](2026-12-21-gcn-gpu-side-measured.md)). Michael asked
for the real cause, aiming at 10x or more. Evidence:
[`docs/probe/gcn-3dmark03-where-the-frame-goes-2026-12-21/`](../probe/gcn-3dmark03-where-the-frame-goes-2026-12-21/).

## Method

V9XPROF over a whole 3DMark03 run (default settings, 1920x1080x32
desktop, 12 min to the score, 399 again). Three windows of the game tests
were resolved to functions with `hal_syms.py`, which places statics. They
were then grouped by cause with `prof_cat.py`:
- 70-100 s: by its functions, the fixed-function test.
- 130-190 s and 220-280 s: shader tests.

Which game test each window is was inferred from its functions and
order, not logged.

## Measured

Share of all samples in each window:

| Cause | 70-100 s | 130-190 s | 220-280 s |
|---|---:|---:|---:|
| Per-vertex walk: the DP2 walker, the in-place path's index range and its depth check | 12.6 % | 27.1 % | 31.5 % |
| Per-vertex conversion to the wide vertex (the CPU path) | 34.3 % | 1.7 % | 7.8 % |
| Vertex and shader copies into the arena | 10.5 % | 5.4 % | 10.6 % |
| Per-draw state, PM4, constants, submission | 12.2 % | 27.3 % | 20.8 % |
| Display flip and scanout polling | 7.9 % | 5.2 % | 2.1 % |
| Application and runtime, KERNEL32 | 21.0 % | 32.0 % | 25.9 % |

By module, the runtime's software vertex processing (D3D9.DLL and its
generated code, "unknown") is:
- 6.0 % of the first window;
- 23.6 % of the second;
- 15.3 % of the third.

The GPU is not what holds these windows:
- The CP fence wait does not appear.
- Flip and scanout polling is 2-8 %.
- The GPU-side record measured fill near half its peak and the ALU near
  a third.

## What it means

**The CPU does all of the vertex work, twice over.**
- The runtime transforms every vertex in software, because the caps
  claim no vertex shader (VertexShaderVersion 0).
- The driver then touches every transformed vertex again:
  - On the in-place path, `v9x_vp_fetch_draw` walks every index twice
    through the generic DP2 walker, with a callback and an integer divide
    per corner, to find the vertex range and to rebase the indices.
  - `v9x_d3d_ps9_fetch` walks them a third time for the depth check.
  - Draws with a depth outside [0, 1], and every fixed-function draw,
    are converted vertex by vertex on the CPU.

**The ceiling of each lever, from these shares:**
- **Driver time to zero, runtime unchanged:** the application, runtime
  and kernel stay. That is 21-32 % of a frame: at most **3.1-4.8x**.
- **The driver's per-vertex work removed (walk, conversion, copies):**
  45-57 % of a frame goes, **1.8-2.3x**.
- **10x or more** needs both of these:
  - the runtime's software vertex processing gone, which means vertex
    shaders and fixed function run on the GPU (the HW VP plan's steps
    4-6);
  - the driver doing no per-vertex work.

  With both, the application's own share (about 5-10 %) bounds the CPU
  side at 10-20x. The GPU then bounds it, at a level these measurements
  do not give.

So per-draw trimming like the two cuts today cannot reach 10x. The cause
is architectural: transformed vertices pass through the CPU twice.

## What the driver can drop now, without the translator

These are needed on the hardware path anyway, and they remove the
per-vertex walk (27-32 % of the shader tests):
- **Read the range from the record.** DRAWINDEXEDPRIMITIVE2 gives
  MinIndex and NumVertices; `V9X_DP2_DRAW` does not carry them, so the
  range is found by walking. Copy the indices as they are, with the
  vertex buffer's base moved, and draw strips and fans as the GPU's own
  primitive types instead of rebuilding lists on the CPU.
- **Clip on the GPU (plan step 5).** The fetch VS outputs clip-space
  positions (w from rhw) and the PA clips near and far. That removes the
  depth walk and the CPU fallback for depth outside [0, 1].

## Not covered

- No game-test fps were read from the result. The windows' tests are
  inferred.
- The GPU-side bound after the CPU work is gone is not measured.
- Only the t630.
