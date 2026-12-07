# PS 3.0 caps, slice 5f3b: 4096-texel textures, 8192 repeats, projected

Date: 2026-12-07. Machine: the i5-4570 with the R7 250 (Oland), Windows 98
SE, DirectX 9.0c. Plan: [`directx9c-shader-model-3.md`](../plans/directx9c-shader-model-3.md),
5f3b. Before it: [`2026-12-07-ps30-caps-5f3-sampler.md`](2026-12-07-ps30-caps-5f3-sampler.md).
Evidence: [`docs/probe/size9-oland-2026-12-07/`](../probe/size9-oland-2026-12-07/).

## What changed

- **4096 a side.** `V9X_D3D_VI_TEXTURE_SIDE_MAX` goes from 2048 to
  4096. The 2048 came from the first Carrizo bring-up, which recorded
  no reason for it; the T# takes 16384. The GCN engines' limits give
  `texture_size_max` from it, so MaxTextureWidth and Height read 4096
  at every DDI level, on the Carrizo's engine as well as the Oland's.
- **13 levels.** `V9X_VI_MIP_LEVELS_MAX` goes from 12 to 13, a 4096
  chain to 1 × 1. Every table sized by it grows by one level: the
  layouts, `create_surface`'s chains and cubes, and the lightweight
  chain's level count.
- **Caps at DDI 9,** for an engine with the new `V9X_D3D_DX9_SIZE`
  bit (the Oland's): MaxTextureRepeat 8192 (2048 before, the DDK
  samples' number), D3DPTEXTURECAPS_TEXREPEATNOTSCALEDBYSIZE, and
  PROJECTED. The last needs nothing new: the core already divides a
  fixed-function stage's pair by its last coordinate
  (`v9x_dp2_fvf_project`), and texldp is lowered (slice 4).

No new exported function.

## Host

- `test_vi_3d`: a 4096 × 4 chain of 13 levels, laid out level by level
  to its 1 × 1 at 91136; 14 levels refused.
- `test_d3d_vi_map`: a 4096-wide texture with 13 levels and a
  4096-tall one mapped; 14 levels and an 8192 side refused.

Both failed before the limits moved.

## Card

The clean HAL from this tree, at PS 2.0. The new V9XD9 `Size9` row runs
each case through a ps_2_0 shader and through fixed function, with
point filtering and WRAP:

| Case | Setup | Read |
|---|---|---|
| Wide13 | 4096 × 4, 13 levels, level k red k × 10h, a texel a pixel (LOD 0), biased 0, 7, 12 | red 00, 70, C0 |
| Tall | 4 × 4096, its last row green, v a texel a pixel from 4032.5/4096 | row 0 red, row 63 (texel 4095) green |
| Repeat | the half-red, half-green texture at u 8000 to 8001 | red, green |
| Projected | (3u, 3v, 0, 3), COUNT4 \| PROJECTED or texldp | red, green; undivided would read green, red |

All 16 pass.

- **Level 12 reading C0** shows the 13th level is placed and filled by
  TEXBLT. A 12-level chain would have clamped the bias to level 11 and
  read B0.
- **V9XD9 still passes everything:** Blend9, Bias9 and Sampler9 pass,
  and the run is `Result=PASS`.
- **Caps:** TextureCaps 34C45h, MaxTextureWidth 1000h, MaxTextureRepeat
  2000h.
- **V9XD32** is `Result=PASS` on the same HAL.

## Not covered

- **Who divides the fixed-function coordinates.** The pre-transformed
  vertices reach the core, whose divide is per vertex; the row's q is
  the same at every vertex, so it cannot tell a per-vertex divide from
  a per-pixel one.
- **A full 4096 × 4096 texture.** About 85 MB with its chain; only the
  long thin ones were made. Whether the heap holds a large one is
  untested.
- **The Carrizo**, which takes the new limit too and was not run.
- **Non-power-of-two textures.** They were already claimed in full
  (POW2 and NONPOW2CONDITIONAL both clear), and the layout lays out
  only powers of two (`v9x_vi_3d_mip_layout`). This slice leaves that
  as it was.
