# PS 3.0 caps, slice 5f6: point size, sprites and TL clipping

Date: 2026-12-07. Machine: the i5-4570 with the R7 250 (Oland), Windows 98
SE, DirectX 9.0c. Plan: [`directx9c-shader-model-3.md`](../plans/directx9c-shader-model-3.md),
5f6. Before it: [`2026-12-07-ps30-caps-5f5-volumes.md`](2026-12-07-ps30-caps-5f5-volumes.md).
Evidence: [`docs/probe/point9-oland-2026-12-07/`](../probe/point9-oland-2026-12-07/).

## What the 9x runtime does (measured)

V9XD9's new Point9 row draws red on blue on the software-vertex-processing
device. It ran three times:

1. On the HAL from d969a841, which claims none of this.
2. On a scratch HAL that claimed D3DFVFCAPS_PSIZE, MaxPointSize 64,
   CLIPPLANESCALEDPOINTS and CLIPTLVERTS, and logged the point states and
   the draws.
3. On this tree.

**With MaxPointSize 1 (run 1).**
- **Sizes.** Size (POINTSIZE 8), Psize (a PSIZE vertex of 4) and Clamp
  (PSIZE 4 under POINTSIZE_MAX 2) all came out right. The runtime drew
  them as triangles itself.
- **Sprites.** Both sprite cases drew nothing at all.
- **TL triangles.** A triangle with z from −0.5 to 1.5 was drawn whole
  with D3DRS_CLIPPING on. Nobody cut it, and no cap asked anyone to.

`V9XD9-baseline-nothing-claimed.TXT`.

**With the caps claimed (run 2).** `V9XD7-points-and-tl-clip.TXT` holds
the logged lines.
- **Points.** Each arrives as one DRAWPRIMITIVE of D3DPT_POINTLIST:
  - POINTSIZE (154), POINTSIZE_MAX (166) and POINTSPRITEENABLE (156)
    come as render states;
  - PSIZE comes in the vertex, FVF 64h: x y z rhw, psize, colour.
- **Sprites.** The sprite's u and v arrive as the application gave them
  (0, 0). The runtime generates no coordinates; that is the driver's job.
- **TL triangles.** The z −0.5 to 1.5 triangle arrives uncut, with
  CLIPPING on as well as with it off. Claiming CLIPTLVERTS hands the cut
  to the driver. The old HAL drew one-pixel points, so every point case
  failed (`V9XD9-measurement-build-claimed.TXT`).
- **CLIPPLANESCALEDPOINTS.** The Point9ClipPlane case draws an
  untransformed size-16 point whose centre lies just outside user clip
  plane 0. The runtime set POINTSIZE 16 and reset it with no draw in
  between: it dropped the point by its centre before the driver saw it,
  with the cap claimed. Under software vertex processing the driver
  never gets the chance to cut such a sprite as a square. The cap is
  therefore **not claimed**. The row now checks the runtime's centre
  clip (all blue) while the cap is not claimed.

## What changed

- **Point size.** `v9x_dp2_point_size` takes the vertex's PSIZE where
  the layout has one, else POINTSIZE. It clamps to POINTSIZE_MIN,
  POINTSIZE_MAX and the claimed 64. A NaN or a value ≤ 0 gives 1, decided
  from the bits.
  - The FVF layout places D3DFVF_PSIZE (20h, the bit DX6 called
    RESERVED1) at 16. A declaration's PSIZE FLOAT1 is placed, and a
    second one is refused.
- **Squares.** `v9x_dp2_sized_point_quad` builds the square centred on
  the point, with corners in the unit quad's order. As a sprite, its
  tu tv run 0 to 1. Side 1 with no sprite is the old unit quad,
  unchanged.
- **Three paths draw sized points.**
  - Fixed function: `v9x_d3d_dp2_point`. Stage 1's pairs also take the
    sprite corners.
  - PS 1.x: `v9x_d3d_ps_point`. Each corner is its own wide end, so the
    sprite coordinates go into t0–t3.
  - PS 2.0–3.0: `v9x_d3d_ps9_point`, which is new. Points under these
    shaders were counted undrawn until now. They are now drawn as squares
    (one pixel where nothing sizes them), with sprite coordinates in all
    eight sets. A triangle the cull mode would remove is turned round, as
    in `v9x_d3d_ps_quad`.
  - Lines under a 2.0 shader are still undrawn.
- **Depth cut.** `v9x_r3d_clip_depth` and `_wide` cut a triangle to
  0 ≤ sz ≤ 1.
  - sz, rhw and the position are linear in screen space, so the cut is
    where sz crosses the plane. The coordinates are perspective-correct
    there, through the clipper's own lerp.
  - The quick test `v9x_r3d_depth_inside` works on the bits, so a NaN is
    outside, and a non-finite sz drops the triangle.
  - It applies while D3DRS_CLIPPING is on, in three places:
    - the fixed-function record run (`v9x_d3d_records_batch`, pairs cut
      alike);
    - `v9x_d3d_ps_add`;
    - `v9x_d3d_ps9_add`.
  - The Oland's indexed fast path declines a pool that has a vertex
    outside the range. The walker's triangles then go through the run.
  - A fixed-function point outside the range goes whole.
- **Gate.** All of this applies only to a DDI 9 context on an engine
  with the new `V9X_D3D_DX9_POINT` bit (the Oland's). Every other
  context draws as before; told MaxPointSize 1, it gets the runtime's own
  sized points.
- **Caps.** A DDI 9 object on such an engine gets D3DFVFCAPS_PSIZE,
  MaxPointSize 64 (the PS 3.0 list's least; a point is two triangles
  whatever its side) and D3DPMISCCAPS_CLIPTLVERTS.
- **Context state.** New fields: CLIPPING (default on), POINTSIZE,
  POINTSIZE_MIN, POINTSIZE_MAX and POINTSPRITEENABLE. Appended fields
  only.
- **New exported functions** (r3d and dp2, host-tested, beside their
  neighbours):
  - `v9x_r3d_depth_inside`, `v9x_r3d_clip_depth`;
  - `v9x_r3d_depth_inside_wide`, `v9x_r3d_clip_depth_wide`;
  - `v9x_dp2_point_size`, `v9x_dp2_sized_point_quad`,
    `v9x_dp2_point_corner`.

## Host

- **`test_r3d_clip`.**
  - The depth range: ends, −0 and NaN.
  - The cut of the −0.5 to 1.5 triangle to x 16–48.
  - Triangles wholly in front or behind.
  - A perspective-correct coordinate at the near plane (rhw 1 to 0.25:
    rhw 0.625, u 0.2), on both vertex kinds.
  - Widths out of range.
- **`test_d3d_dp2`.**
  - The FVF PSIZE offset.
  - The square of side 8: corners, colour kept, and sprite coordinates.
  - Side 1 as the unit quad.
  - The size rules: vertex over state, clamps, the limit, 0, negative
    and NaN.
- **`test_d3d_dp2_dx9`.** A declaration's PSIZE; FLOAT2 and a second
  PSIZE refused.
- Every new assertion failed against stubs before the implementation.
- **Mutations.** Each of these was caught:
  - the far plane moved to 2;
  - a sprite corner's v flipped.

## Card

This tree's HAL, at PS 2.0, after a reset.

| Case | Read |
|---|---|
| Point9Size: POINTSIZE 8 at (32, 32) | x 27 blue, 28 / 32 / 35 red, 36 blue; y 28 red |
| Point9Psize: PSIZE 4 | 29 blue, 30 and 33 red, 34 blue |
| Point9Clamp: PSIZE 4, POINTSIZE_MAX 2 | 30 blue, 31 and 32 red, 33 blue |
| Point9SpriteFf / SpritePs: sprite of 16, quadrant texture | red, green, yellow and white quadrants; 21 blue |
| Point9ClipPlane (cap not claimed) | all blue: the runtime's centre clip |
| Clip9TlZFf / Clip9TlZPs: z −0.5 to 1.5, CLIPPING on | x 8 blue, 20 and 44 red, 56 blue |
| Clip9TlZOff: the same, CLIPPING off | all red |

V9XD9 is `Result=PASS`, every earlier row included. V9XD32 is
`Result=PASS`. Both runs had to be repeated once: the first exec after
the reset failed with a transport error and fetched the previous run's
reports. Those were recognised by their claims (ScaledClaimed 1 on a HAL
that does not claim it) and discarded.

## Not covered

- **Lines under a 2.0–3.0 shader.** Still undrawn.
- **POINTSCALEENABLE.** That is the runtime's, under software vertex
  processing: it hands over the scaled PSIZE. Not exercised here.
- **Sprites of more than one stage in fixed function.** Only stage 0 was
  drawn on the card, though the pairs take the coordinates too.
- **The depth cut on DX5–DX8 contexts.** Not applied; nothing claims
  CLIPTLVERTS to them.
- **A game.** None was run with sprites or TL geometry crossing the
  depth range.
