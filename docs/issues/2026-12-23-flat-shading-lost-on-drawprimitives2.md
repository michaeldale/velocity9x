# Flat shading draws as Gouraud through DirectX 8 and 9 on the HD 4600

Date: 2026-12-23. Status: closed, fixed in be5bdc4a and cae2df91.
Both causes below were right; fans had the wrong vertex too. Measured on
the HD 4600, GMA 950, VMware guest and t630
([record](../decisions/2026-12-23-flat-shading-takes-the-right-vertex.md)).

Evidence:
[`../probe/hd4600-dispbench-vertex-path-2026-12-23/`](../probe/hd4600-dispbench-vertex-path-2026-12-23/),
four DB3D8 reports (DirectX 8 and 9, 16 and 32 bpp), sections
`Test.Draw.FlatIndexed.*`.

## Seen

A full-screen quad of two indexed triangles, vertices A, B, C, D, indices
0 1 2 and 3 2 1, under `D3DSHADE_FLAT`. Direct3D gives each triangle its
first vertex's colour, so A's and D's. Every probe reads a blend of the
corners instead. At 32 bpp, fixed pipeline, DirectX 8 and 9 alike:

| Probe | Expected | Read |
|---|---|---|
| `First.0`, near A | DC2828 | B8383A |
| `First.1`, near C | DC2828 | 3A38B8 |
| `First.2`, near B | DC2828 | 3AA83A |
| `Second.0`, near D | C8C828 | A8B83A |

- The first triangle's three values are exactly what a Windows 11 PC's
  Direct3D reads when the same test is built to ask for Gouraud.
- It fails for mixed diffuse, for one diffuse with mixed specular, and as
  an indexed strip; with XYZRHW vertices in the fixed pipeline, with
  ps.1.1, and with vs.1.1 and ps.1.1.
- `OneColour` passes, as it must: flat and Gouraud are then the same.
- The unmodified test passes on Windows 11 through both interfaces, with
  software and hardware vertex processing.

## Cause, by reading (at e6e283f7)

The core is meant to copy the first vertex's colour and specular to the
other two, and engines rely on it: `d3d_hsw.c` sets `d->flat = 0u` with
"the core copies the provoking vertex", and `draw_indexed` declines a flat
call because "the list path copies the provoking vertex's colours".

`v9x_d3d_apply_flat_shading` has one caller,
`v9x_d3d_render_primitive_body`, the RenderPrimitive callback of the old
execute-buffer interface. The list path (`v9x_d3d_draw_list`, then
`v9x_r3d_draw_list`), which DrawPrimitives2 uses, does not call it, and
neither does the shader path (`v9x_d3d_ps_add`, `v9x_d3d_ps_take`), which
never reads `shade_mode`. So a flat indexed call is declined by the engine
and then drawn as Gouraud by the list path.

This is the gap the
[2026-09-17 record](2026-09-17-flat-shading-is-claimed-and-the-provoking-vertex-is-not-programmed.md)
was closed for: it says the core copies "before any engine draws", which
holds for RenderPrimitive only.

## Reach, by reading

- Non-indexed draws take the same list path, so they should fail too. The
  test draws indexed only.
- Engines that leave flat shading to the core should all fail this way:
  Haswell and Gen3 by their own comments. Others handle flat themselves
  (Rage 128, Mach64, Matrox, SiS 6326 among them) and may be right.
- Mostly invisible: a program that asks for flat shading often gives a
  triangle one colour. Half-Life does (00fa027c).

## Not known

- Which driver build was installed. The machine's last remote restart was
  2026-12-22 20:31, so 00fa027c (22:38, one-colour flat calls taken whole)
  was probably not on it. That change does not alter mixed-colour calls.
- Whether DirectX 5 to 7 programs show it. They reach the list path as
  well.

## To do

1. Copy the first vertex's colour and specular where triangles are staged
   for the list path, before the clip, so cut triangles keep the colour.
   The cull does not reorder a triangle's first vertex.
2. The same on the shader path, for the diffuse and specular inputs, or
   the engine's own flat control there (`d->flat` exists on Haswell).
3. Check that engines with their own flat handling are unchanged.
4. Add a flat case with three vertex colours to V9XD32, non-indexed and
   indexed. T1, T4 and T14's flat triangles have one colour each, so none
   of them could see this.
5. Re-run `DB3D8 /only:Draw` on the HD 4600 and the GMA 950.

## 2026-12-23, second fault: a strip's odd triangles take the wrong vertex

The same tests on the VMware guest (VM-W98SE, SVGA3D, dispbench 0.13.0,
DirectX 8 and 9 at 16 and 32 bpp;
[`../probe/vm-dispbench-vertex-path-2026-12-23/`](../probe/vm-dispbench-vertex-path-2026-12-23/)).
That engine passes the shade mode to the host, so flat shading works and
the indexed lists pass. `FlatIndexed.Strip` fails on every path. At 32 bpp,
vertices red, green, blue, yellow, indices 0 1 2 3:

| Triangle | Expected | Read |
|---|---|---|
| first (0, 1, 2) | vertex 0, DC2828 | DC2828 |
| second (1, 2, 3) | vertex 1, 28C828 | **vertex 2, 2828DC** |

The second triangle is one colour throughout, the wrong one. Windows 11
gives vertex 1's, as Direct3D defines it: a strip's triangle i takes
vertex i.

**Cause, by reading (at 1d232dc4).** Strips become lists with each odd
triangle's first two vertices swapped, to keep one winding: (i + 1, i,
i + 2). That puts vertex i + 1 first, and the first is the one flat
shading reads. Swapping the last two instead, (i, i + 2, i + 1), has the
same winding and leaves vertex i first. The swap is in:

- `d3d_dp2.c`: `V9X_DP2OP_TRIANGLESTRIP`,
  `V9X_DP2OP_INDEXEDTRIANGLESTRIP`, and the `V9X_D3DPT_TRIANGLESTRIP` case
  of the DirectX 8 and 9 draw walker;
- `d3d_core.c`: the DrawOneIndexedPrimitive expansion, whose comment says
  the order decides the provoking vertex.

`tests/host/test_d3d_dp2.c` asserts the present order ("A strip swaps every
odd triangle's first two vertices") and must change with it.

**Bearing on the first fault.** The walker is shared by every engine. With
the first-vertex copy added to the list path alone, the HD 4600's strips
would still show this one. The two should be fixed together.

**Not known.** Engines that take a strip whole, or unroll it themselves
(Haswell's `draw_indexed` pieces), were not read for this. Fans were not
tested. The guest's driver build was not recorded; it last restarted on
2026-12-21, and the SVGA3D engine's own sources have not changed since
2026-12-16.

**To do, added.** Change the swap in all four places and the host test;
give V9XD32's new flat case a strip and a fan; re-run `DB3D8 /only:Draw` on
the VMware guest as well, and `Cull` with it, as the winding must not move.
