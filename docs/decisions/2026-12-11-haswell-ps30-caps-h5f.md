# PS 3.0 caps on Haswell, H5f: blending, bias, sampler, sizes and points drawn; volumes and stencil next

Date: 2026-12-11. The 4570 (HD 4600), boots 461-464. Plan:
[`haswell-ps20-ps30-pixel-shaders.md`](../plans/haswell-ps20-ps30-pixel-shaders.md),
H5f. Evidence:
[`docs/probe/haswell-ps30-h5f-2026-12-11/`](../probe/haswell-ps30-h5f-2026-12-11/).
Before:
[`2026-12-11-haswell-ps30-probes-vpos-and-density.md`](2026-12-11-haswell-ps30-probes-vpos-and-density.md).
The Oland's same slices:
[5f1](2026-12-07-ps30-caps-5f1-blending.md),
[5f2](2026-12-07-ps30-caps-5f2-bias.md),
[5f3](2026-12-07-ps30-caps-5f3-sampler.md),
[5f3b](2026-12-07-ps30-caps-5f3b-sizes.md),
[5f6](2026-12-07-ps30-caps-5f6-points.md).

PixelShaderVersion 3.0 is claimed only with every bit of
`V9X_D3D_DX9_PS30_LIST`. Haswell's limits now carry five of the seven:
BLEND, BIAS, SAMPLER, SIZE and POINT, each claimed once its V9XD9 row
passed on the card. VOLUME and STENCIL are not drawn yet, so this
build still claims PS 2.0.

## What changed

The core already carried every state (the Oland's slices). Haswell's map
and builders now draw them. The pure parts are in `d3d_hsw_map.c`, under
host test.

- **Blending (H5f1).**
  - `v9x_d3d_hsw_blend` makes BLEND_STATE from the draw.
  - Gen's colour function is D3DBLENDOP less one. MIN and MAX get ONE
    factors, as Mesa's i965 sets them for GL.
  - BOTH* as a source sets both factors.
  - BLENDFACTOR and its inverse are CONST_COLOR (7) and INV_CONST_COLOR
    (17h). The D3DCOLOR goes into COLOR_CALC_STATE DW2-5 as floats:
    `v9x_intel_hsw_cc_state` takes a constant.
  - DESTALPHA is ONE and INVDESTALPHA ZERO. No target here keeps alpha
    for Direct3D: 565 has none, XRGB8888's is written off, and the
    X1R5G5B5 target's top bit is the shader's.
  - COLORWRITEENABLE's channels go into the write-disable nibble.
  - The old static factor table in `d3d_hsw.c` is gone. DESTALPHA was
    refused before.
- **Bias (H5f2).**
  - DEPTHBIAS times 2^16 (D16) or 2^24 (D24X8) is 3DSTATE_SF DW4's
    constant. SLOPESCALEDEPTHBIAS is DW5's scale unchanged. DW1 9:7
    enable the offset for solid, wireframe and point. These are Mesa's
    GEN6_SF_GLOBAL_DEPTH_OFFSET_* bits, recalled, not read in the PRM.
  - The two SF builders take the constant and scale, and the draw
    carries them in two appended fields.
  - MIPMAPLODBIAS is SAMPLER_STATE DW0 13:1, S4.8, clamped to
    [-16, 4095/256]. It is converted by `fistp`, as in `d3d_vi_map.c`.
    The Gen6 builder ignores it.
- **Sampler (H5f3).**
  - `v9x_d3d_hsw_sampler_dw3` gives each axis its own TEXCOORDMODE:
    CLAMP_BORDER 4 and MIRROR_ONCE 5 beside WRAP, MIRROR and CLAMP. Z
    takes the combined address.
  - A ratio of 2 or more is Maximum Anisotropy at DW3 21:19, (ratio/2)-1,
    16 the most. Linear minification becomes MAPFILTER_ANISOTROPIC, as
    in Mesa's i965. The 21:19 field is recalled from genxml, not read.
  - Each sampler has its own border colour: four floats, red first, in
    32 bytes. Fixed function's two units use the 64 bytes at
    `V9X_HSW_SHADE_BORDER_COLOR`. A shader's sixteen samplers use a new
    512-byte block at `V9X_HSW_SHADE_PS20_BORDER` (1AC0h; PS20_END
    moves to 1CC0h, under VS_END). Gen6 keeps one zeroed colour for all,
    since its colour is 12 dwords.
- **Sizes (H5f3b).**
  - `V9X_HSW_MIP_LEVELS_MAX` goes from 12 to 13. The tree's rule lays a
    4096 edge out to 1 × 1, with the pitch 8192 and the rows 6144 at
    2 bytes a texel.
  - Haswell's `texture_size_max` is 4096.
  - The texture and caps checks read `v9x_d3d_hsw_texture_side_max`.
    That keeps Ivy Bridge and Sandy Bridge at 2048: the draw code read
    Haswell's table for all three, and neither has run past 2048.
  - 8192 repeats and projection are the core's.
- **Points (H5f6).** The core draws sized points and sprites as quads,
  and cuts TL triangles to 0 ≤ z ≤ 1, for any engine with the bit.
  Haswell needed only the claim.

No new exported function beyond the map's. `v9x_intel_hsw_cc_state`,
`_sf_screen_cull` and `_sf_vertex` gained arguments.

## Host

- `test_d3d_hsw_map`:
  - blending: every op, BOTH* in both directions, DESTALPHA, the factor
    constant's floats and the write mask;
  - bias: D16 and D24 steps, sign, the slope scale, and the LOD clamp
    and NaN;
  - the sampler: each mode alone and per axis, refusals, anisotropy 1 to
    64 and an odd ratio, the border floats.
- `test_intel_hsw_3d`:
  - COLOR_CALC_STATE's constant;
  - the LOD bias at 13:1;
  - the SF offset words in both builders;
  - the 13-level 4096 tree, with 14 levels refused.
- Planted bugs, one at a time, with the FAIL lines each produced:

  | Bug | FAIL lines |
  |---|---|
  | BLENDOP not less one | 5 |
  | DESTALPHA dropped | 2 |
  | D16 and D24 steps swapped | 3 |
  | LOD bias not clamped at its top | 1 |
  | U and V swapped | 2 |
  | Border colour alpha first | 1 |
  | Slope scale in DW6 | 2 |
  | LOD bias at bit 3 | 1 |
  | Blend constant from DW1 | 2 |

  All caught. A tenth, the anisotropy ratio not halved, did not apply
  (the pattern held a slash) and proves nothing.

## Card

V9XD9 from `C:\V9XOL`, V9XD32 from `C:\V9XREL`. Each run installs the
HAL alone by WININIT and resets the machine.

| Boot | Claimed | Row | Result |
|---|---|---|---|
| 461 | BLEND | Blend9, shader and fixed function | 8 of 8 each: PASS |
| 462 | + BIAS, SAMPLER | Bias9: D16 and D24 depth pairs, LOD 0/1/2/-1 | PASS |
| 462 | | Sampler9: border, white, mirror-once, wrap, split U/V, aniso | PASS |
| 463 | + SIZE | Size9: 4096 wide, 13 levels at LOD 0, 7, 12; tall; 8192 repeats; projected | PASS |
| 464 | + POINT | Point9: size, PSIZE, clamp, sprites, clip plane; Clip9 TL z | PASS |

Every run's V9XD9 is `Result=PASS` and V9XD32 `Result=PASS`. Before the
POINT claim, the Point9 sprite and Clip9 TlZ lines read FAIL, as in every
clean run since H4: they are not claimed, and the runtime draws
nothing for a sprite.

The pixels are R5G6B5. Blend9's SUBTRACT reads B89C78, which is BF9F7F
at five and six bits. Bias9's pairs, a factor of two apart around each
threshold, all land on the right side for both depth formats, so neither
the 2^n step nor the slope scale is off by two. Sampler9's border reads
206098, the colour FF2060A0 at five and six bits, with red and blue
apart, so the floats' order is right.

## Not done

- **Volumes (VOLUME).** The lowering already takes `dcl_volume` with
  three coordinates. Gen7 lays a 3D surface's level L out with 2^L slices
  to a row of slices (Mesa's Gen4-8 3D layout, recalled). Above level 0,
  slice z sits at x (z mod 2^L) wL and y (z >> L) hL, which no single
  lSlicePitch describes once a level has more slices than 2^L: a volume
  deeper than 4. The core's VOLUMEBLT copies by slice pitch, so it needs
  the engine to say where each slice is.
- **Stencil (STENCIL).** Haswell's `stencil_bits` is 0. Gen7 keeps
  stencil in a separate W-tiled buffer (3DSTATE_STENCIL_BUFFER), not in
  the depth cell. A D24S8 would be placed as Z24X8 plus a stencil plane,
  as the Oland's DB plane is. Clears would be draws writing the
  reference.
- **Ivy Bridge and Sandy Bridge** claim none of this (H6). Ivy Bridge
  runs the same map, but its tables keep `dx9_features` 0 and 2048
  sides.
- **Unmeasured:** non-square anisotropy, and a 4096 texture's sampling
  beyond what Size9 draws.
