# DirectX 8: pre-transformed triangles are drawn outside depth 0 to 1

Date: 2026-12-23. Status: closed, fixed in be5bdc4a: the cut follows
`D3DRS_CLIPPING` in DirectX 8 contexts too. `NearCut` passes on the
HD 4600, GMA 950, VMware guest and t630; its cost was not measured
([record](../decisions/2026-12-23-flat-shading-takes-the-right-vertex.md)).

Evidence:
[`../probe/hd4600-dispbench-vertex-path-2026-12-23/`](../probe/hd4600-dispbench-vertex-path-2026-12-23/),
sections `Test.Draw.NearCut.*` of the four DB3D8 reports.

## Seen

An indexed XYZRHW quad whose depth runs from -0.5 at its left edge to 1.5
at its right, with `D3DRS_CLIPPING` and Z on. Only the middle half is
inside 0 to 1, and only it should be drawn.

| Path | DirectX 9 | DirectX 8 |
|---|---|---|
| XYZRHW, fixed pipeline | cut | **drawn whole** |
| XYZRHW, ps.1.1 | cut | **drawn whole** |
| vs.1.1 and ps.1.1 | cut | cut |

In the failing rows the probes at depths -0.375, -0.125, 1.125 and 1.375
hold the quad's colour ramp instead of black, at 16 and 32 bpp. Depth 1.125
passing a LESSEQUAL test against a buffer cleared to 1 suggests depth is
clamped rather than cut. On Windows 11 every row passes through both
interfaces.

## Cause, by reading (at e6e283f7)

`v9x_d3d_depth_clipped` answers yes only where `v9x_d3d_points_sized` does,
and that needs a DirectX 9 context (`context->ddi9 != 0`). The
[2026-12-07 decision](../decisions/2026-12-07-ps30-caps-5f6-points.md)
left this out on purpose: "The depth cut on DX5-DX8 contexts. Not applied;
nothing claims CLIPTLVERTS to them."

The driver does not claim it, but the program is told so. In DirectX 8 on
this machine `PrimitiveMiscCaps` reads 0x272, which includes
`D3DPMISCCAPS_CLIPTLVERTS` (0x200). dispbench's reports from the GMA 950
(0x270) and the VMware guest (0x272) have it too, and nothing in the driver
sets it for DirectX 8, so the runtime appears to add it. A program that
reads the caps may therefore leave the cut to Direct3D, and here nobody
makes it.

## Not known

- Why the DirectX 8 runtime does not make the cut itself when the driver
  has not claimed the cap.
- Whether DirectX 5 to 7 programs are affected; dispbench has no such test
  for them.
- Whether any game shows it. Programs that send transformed vertices
  usually clip to the near plane first. No report is tied to this.
- Which driver build was installed; the last remote restart was 2026-12-22
  20:31.

## To do

1. Decide whether the depth cut should follow `D3DRS_CLIPPING` in
   DirectX 8 contexts as well. The cut exists in the core
   (`v9x_d3d_records_depth`, `v9x_d3d_ps_add`); only the condition is
   DirectX 9's. The state's default is on, so this reaches every DirectX 8
   program: measure the cost of testing each vertex.
2. `v9x_d3d_draw_indexed_whole` must then decline, or cut, a call with a
   vertex outside the range.
3. Re-run `DB3D8 /dx8 /only:Draw` on the HD 4600 and the GMA 950.
