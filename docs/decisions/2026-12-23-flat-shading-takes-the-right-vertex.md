# Flat shading takes the right vertex on every Direct3D path

Date: 2026-12-23. Commits be5bdc4a, b2628d55, cae2df91.

Closes [flat shading draws as Gouraud](../issues/2026-12-23-flat-shading-lost-on-drawprimitives2.md)
and [DirectX 8 depth not cut](../issues/2026-12-23-dx8-pretransformed-depth-not-cut.md).

Evidence: [`../probe/flat-shading-2026-12-23/`](../probe/flat-shading-2026-12-23/),
one folder per machine and, in it, per build. The VMware guest's reports
from before are in
[`../probe/vm-dispbench-vertex-path-2026-12-23/`](../probe/vm-dispbench-vertex-path-2026-12-23/),
the HD 4600's in
[`../probe/hd4600-dispbench-vertex-path-2026-12-23/`](../probe/hd4600-dispbench-vertex-path-2026-12-23/).

## The rule

Counting from 0, a list triangle takes its first vertex's colour, a strip's
triangle i takes vertex i, and a fan's triangle i takes vertex i + 1.

V9XD32's new T25 draws a list, a strip and a fan, indexed and not, on
Direct3D's own RGB software device first and then on the driver. The
software device gave exactly those vertices on all four machines. The
specular colour's alpha stays interpolated by Microsoft's documentation;
that part is not measured.

## What was wrong

| Fault | Where | Fix |
|---|---|---|
| Flat drawn as Gouraud | The first-vertex copy was called from RenderPrimitive only | The core flattens each triangle once, before any cut, on every path |
| A strip's odd triangles took the wrong vertex | (i + 1, i, i + 2) puts vertex i + 1 first | (i, i + 2, i + 1): same winding, vertex i first |
| Fans took the hub | The hub was put first | (i + 1, i + 2, hub) |
| DirectX 8 pre-transformed triangles drawn outside depth 0 to 1 | The core's cut was for DirectX 9 contexts only | It follows `D3DRS_CLIPPING` in DirectX 8 contexts too |
| GCN, hardware vertex processing: flat drawn as Gouraud | `SPI_INTERP_CONTROL_0` `FLAT_SHADE_ENA` never set | Set; the pixel shader reads the first vertex's colours |
| GCN, hardware vertex processing: a small viewport did not clip | `PA_SC_MODE_CNTL_0` `VPORT_SCISSOR_ENABLE` never set | Set |

Paths where the chip reads the program's vertices itself decline a flat
draw unless it has one colour, or use the chip's own flat control.

## Measured

| Machine | Before | After |
|---|---|---|
| HD 4600 (i5-4570) | T25: 12 of 12 rows wrong | T25 passes |
| GMA 950 netbook | DB3D8 Draw, 32 bpp: 142 of 280 probes fail in DirectX 8, 126 in DirectX 9 | 8 and 0 fail |
| VMware guest | T25: 6 of 12 rows wrong | T25 passes |
| HP t630 (Carrizo) | T25: 12 of 12 rows wrong | T25 passes |

- **DB3D8 0.13.0, DirectX 8 and 9 at 16 and 32 bpp:** all 280 Draw probes
  pass on the HD 4600, VMware and the t630. The GMA 950's 8 are a separate
  fault, with the old driver too
  ([issue](../issues/2026-12-23-gen3-dx8-drops-triangles-past-the-limit.md)).
- **Cull, DirectX 8 and 9 at 32 bpp:** all 156 probes pass on all four, so
  the winding did not move.
- **V9XD32:** no failure at DDI 7 on any of the four, nor at DDI 5 and 6 on
  the HD 4600, GMA 950 and t630.
- **V9XD9:** 158 rows pass on the HD 4600 and the t630. The GMA 950 has the
  seven failures it had before.

### The t630 with hardware vertex processing

`/device:tnlhal` asks for it; the default device does not, so the runs
above say nothing about the chip's own vertex shader.

| Build | Draw probes that pass, 32 bpp |
|---|---|
| be5bdc4a | 234 of 280 |
| b2628d55 | 268 of 280 |
| cae2df91 | 280 of 280, and at 16 bpp |

be5bdc4a had set each input's `FLAT_SHADE` bit and drew Gouraud. b2628d55
read the first vertex's value in the shader and explained the Gouraud
result by saying the bit does not change interpolation. **That explanation
was wrong.** The bit was ignored, because its global enable was off; the 12
failures left, all in the second triangle of a strip or fan, showed it. The
kernel's `clearstate_vi.h` leaves both enables at 0.

## Installed

HD 4600 boot 582, netbook 506 and VMware 78 run be5bdc4a. The t630 runs
cae2df91 at boot 75. The two later commits change GCN code only.

## Not measured

- **Haswell's flat control for its own T&L.** No reachable machine offers
  a DirectX 7 T&L device, so T25's third pass was skipped on all four.
- **The smooth alpha beside a flat specular colour,** on any chip.
- **The cost of the DirectX 8 depth test,** one compare per vertex.
- **Every other family.** Rage, Matrox, S3, SiS, NVIDIA, 3dfx, and the
  Radeon engines other than Carrizo get the new vertex order and the core's
  copy, checked by host tests only.
- **The Cezanne** was offline for these runs. It passes the same tests
  since ([record](2026-12-23-cezanne-glide-textures-and-flat-shading.md)).
- **DirectX 8 with hardware vertex processing.** The driver does not offer
  it; the t630 refuses the device.
