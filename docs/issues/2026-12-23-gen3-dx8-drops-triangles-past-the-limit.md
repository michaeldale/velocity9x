# GMA 950, DirectX 8: a triangle reaching past 4096 pixels is not drawn

Date: 2026-12-23. Status: **fixed on Gen3 and on every card the core clips
for; measured on the GMA 950. Open for the Rage 128, GeForce 8 to 200 and,
past 8192 pixels, the HD 4600** (last section). First measured on the
GMA 950 netbook.

Evidence:
[`../probe/flat-shading-2026-12-23/gma950/`](../probe/flat-shading-2026-12-23/gma950/),
sections `Test.Draw.GuardBand.*` of the DirectX 8 reports.

## Seen

One indexed call draws a triangle reaching 4000 pixels past the 640x480
target, its long edge through the centre, and a small one on screen.

| Path | DirectX 8 | DirectX 9 |
|---|---|---|
| XYZRHW, fixed pipeline | **large triangle missing** | drawn |
| XYZRHW, ps.1.1 | **large triangle missing** | drawn |
| vs.1.1 and ps.1.1 | drawn | drawn |

The small triangle is drawn in every case. It is the same at 16 and 32 bpp,
and with the build before the flat-shading change (`before/`), so that
change did not cause it. The HD 4600, the VMware guest and the t630 draw it
in DirectX 8.

## Cause, by reading (at cae2df91)

The triangle's furthest corner is at x = 4320. Gen3's `coordinate_limit` is
4096 (`d3d_i9xx.c`), and `v9x_d3d_draw_list` hands that to the list builder
as `guard_limit`, which drops a triangle past it. The DirectX 9 path on
Gen3 cuts one instead. The HD 4600's limit is 8192, which this triangle
does not reach; a larger one may be lost there too.

## Not known

- Whether any game shows it. The driver tells DirectX 6 and later programs
  its guard band, and one that reads it clips first.
- Whether DirectX 5 to 7 programs lose the triangle as well. They use the
  same list builder.

## To do

Cut the triangle to the limit in the list builder, as the DirectX 9 path
does, instead of dropping it; then re-run `DB3D8 /dx8 /only:Draw` on the
GMA 950.

## 2026-12-23, later: not only Gen3

Evidence:
[`../probe/remote-dispbench-direct3d-2026-12-23/`](../probe/remote-dispbench-direct3d-2026-12-23/).
The same check on five remote-help machines, DirectX 8:

| Chip | Driver | `coordinate_limit` | Large triangle |
|---|---|---|---|
| GMA 900 | 1.11.0, unreleased | 4096 | **missing**, 16 and 32 bpp |
| Voodoo5 | 1.10.0 | 2048 | **missing**, 16 bpp |
| RIVA 128ZX | 1.10.0 | 2048 | **missing**, 16 bpp |
| Radeon HD 7570 | 1.10.0 | 8192 | drawn |
| HD 2500 | 1.9.0 | 8192 | drawn |

This agrees with the cause above: it is lost wherever the limit is below
the triangle's 4320. By reading, `v9x_r3d_clip_triangle_rect`
(`r3d_clip.c`) returns nothing for a vertex past `guard_limit`. The NV34
and Rage 128 limits are 2048 as well, so they should lose it too; neither
was run.

## 2026-12-23, later still: the fix

The core's clipper (`r3d_clip.c`) refused any vertex past the engine's
`coordinate_limit` before cutting anything. It had no need to: what it cuts
always lies on the target, so nothing it returns can be out of the engine's
range. It now refuses only a coordinate that is not finite or is more than
2^20 pixels out, where single precision no longer places a cut to within a
sixteenth of a pixel. That covers the fixed pipeline, two-stage draws and
pixel shaders, at every DirectX level.

A host test with this triangle failed before the change and passes after it
(`test_far_vertex_is_cut`). `run-checks.ps1` passes.

Evidence:
[`../probe/clip-far-triangles-2026-12-23/`](../probe/clip-far-triangles-2026-12-23/),
HAL SHA-256 `92475bcd...`, built from b7ff199d with this change uncommitted.

| Machine | DB3D8 `Draw`, DirectX 8 and 9, 16 and 32 bpp | V9XD32, DDI 5 and 6 | V9XD9 |
|---|---|---|---|
| Netbook, GMA 950, boot 507 | 280 of 280 in each of four runs; DirectX 8 had 8 failures a run before | pass | the same 7 rows fail as before |
| i5-4570, HD 4600, boot 584 | 280 of 280 in each of four runs | pass | 158 of 158 |

Not run: the GMA 900, Voodoo5 and RIVA 128ZX that lost the triangle, and any
other card the core clips for. They use the same code. No game was tried, and
whether any game showed the fault is still not known.

## Still open, by reading

These engines are sent triangles whole and drop one past their own limit
before the core's clipper is asked:

| Engine | Limit | Where |
|---|---|---|
| Rage 128 | 2048 | `v9x_d3d_r128_vertex_check` |
| GeForce 8 to 200 (NV50) | 8192 | `v9x_d3d_nv50_guard` |
| HD 4600 and its Gen7 relatives, DirectX 8 and earlier | 8192 | `v9x_d3d_hsw_guard` |

The Rage 128 should lose this very triangle; the other two only a larger one.
Neither a Rage 128 nor an NV50 card is fitted here now. GCN and the VMware
adapter clip in hardware and are not affected.
