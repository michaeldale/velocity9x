# PS 3.0 caps, slice 5f1: DirectX 9's blending on the GCN engine

Date: 2026-12-07. Machine: the i5-4570 with the R7 250 (Oland), Windows 98
SE, DirectX 9.0c. Plan: [`directx9c-shader-model-3.md`](../plans/directx9c-shader-model-3.md),
step 4's 5f, first slice. Evidence: [`docs/probe/blend9-oland-2026-12-07/`](../probe/blend9-oland-2026-12-07/).

## What 5f is

Microsoft's "Reporting Capabilities for Shader 3 Support" (Windows driver
documentation; its pixel shader 3.0 part), against the caps the clean HAL
publishes (V9XD9's `Caps00`-`Caps75`), leaves: 4K textures and 8K
repeat, 16x anisotropy, mip LOD bias, depth bias and slope-scale depth
bias, colour write enable, blend ops, the destination-alpha,
SRCALPHASAT, BOTH* and BLENDFACTOR blends, projected and volume
textures, border, mirror-once and independent-UV addressing, the eight
stencil ops with two-sided stencil, and point size. The plan now cuts
that into 5f1-5f7. This record is 5f1.

## What changed

- **States.** D3DRS_BLENDOP (171), BLENDFACTOR (193) and
  COLORWRITEENABLE (168) are kept in the context (defaults ADD,
  FFFFFFFFh, Fh, set with the stencil defaults at every context start
  and reset) and carried through `d3d_state.c` to three new
  `V9X_R3D_DRAW` fields: `blend_op`, `blend_factor`, and
  `color_write_off` (the channels left alone, so 0, which the render
  interface and every other caller leave, writes all). New r3d
  constants: D3DBLEND 12-15 and D3DBLENDOP 1-5.
- **The GCN map** (`d3d_vi_map.c`):
  - DESTALPHA is ONE and INVDESTALPHA ZERO. No target here keeps alpha
    (XRGB8888's is written off, RGB565 has none), and 1 is what
    Direct3D gives such a target. These were refused before.
  - BOTHSRCALPHA and BOTHINVSRCALPHA as a source set both factors and
    leave the destination unread.
  - BLENDFACTOR and INVBLENDFACTOR are CONSTANT_COLOR and
    ONE_MINUS_CONSTANT_COLOR, with the D3DCOLOR in the constant.
  - BLENDOP sets COLOR_COMB_FCN and ALPHA_COMB_FCN. MIN and MAX force
    the factors to ONE, as radeonsi does for GL's, since Direct3D takes
    those of the colours unscaled. A value past MAX is refused.
  - COLORWRITEENABLE takes channels off CB_TARGET_MASK. All of R, G and
    B off is no write.
- **Registers** (`vi_3d.c`): CB_BLEND_RED..ALPHA (A105h-A108h, Mesa's
  sid.h) when the draw states a constant; `V9X_VI_BLEND_COMB` and the
  CONSTANT_COLOR factor codes in `vi_3d.h` (macros, no new function).
- **Channel order.** The fixed-function PS exports B G R A in memory
  order; a shader draw exports R G B A through a component swap (ALT,
  or STD_REV for RGB565). CB_TARGET_MASK and the blend constant name
  export channels: radeonsi writes GL's RGBA mask and colour there
  whatever the format's swap. So the map builds them for the
  fixed-function order and `d3d_vi.c` exchanges red and blue for the
  shader draws (`v9x_d3d_vi_export_rgba`, static).
- **Caps** at DDI 9, for an engine whose new limits field `blend9`
  says so (APPENDED to `V9X_D3D_ENGINE_LIMITS`; the Oland's):
  D3DPMISCCAPS_COLORWRITEENABLE and BLENDOP; source DESTALPHA,
  INVDESTALPHA, SRCALPHASAT, BOTHSRCALPHA, BOTHINVSRCALPHA,
  BLENDFACTOR; destination DESTALPHA, INVDESTALPHA, BLENDFACTOR. These
  are the PS 3.0 list's sets exactly. DDI 8's caps are unchanged,
  though its draws now get the same map.

No new exported function. Two structures gained appended fields
(`V9X_D3D_ENGINE_LIMITS.blend9`, `struct v9x_vi_tl_draw`'s blend
constant).

## Host

- `test_d3d_state`: the three states route, and the D3DBLEND and
  D3DBLENDOP numbers hold.
- `test_d3d_vi_map`: every factor and op, the constant's channel order,
  BOTH* refused as a destination, an op past MAX refused, the write
  mask on XRGB8888 and RGB565.
- `test_vi_3d`: the COMB_FCN bits, and CB_BLEND_RED..ALPHA written only
  when stated.
- Two mutations were each caught: SUBTRACT mapped as REVSUBTRACT, and
  the constant never emitted.

## Card

The clean HAL from this tree (PS 2.0 claimed, no measurement code). The
new V9XD9 `Blend9` row clears to (40h, 60h, 80h). It draws each case
twice: under a ps_2_0 shader (oC0 = c31), and in fixed function from the
vertex colour. Red and blue differ in every expected colour, so a
channel exchanged in either path would show.

| Case | Source | Expected | Shader | Fixed function |
|---|---|---|---|---|
| REVSUBTRACT, ONE/ONE | 202020 | 204060 | 204060 | 204060 |
| SUBTRACT, ONE/ONE | FFFFFF | BF9F7F | BF9F7F | BF9F7F |
| MIN | 8020FF | 402080 | 402080 | 402080 |
| MAX | 8020FF | 8060FF | 8060FF | 8060FF |
| BLENDFACTOR/INV, factor FFFF0000 | C01010 | C06080 | C06080 | C06080 |
| BOTHINVSRCALPHA, alpha 40h | FF0000 | CF1820 | CF1820 | CF1820 |
| DESTALPHA/INVDESTALPHA | 808080 | 808080 | 808080 | 808080 |
| COLORWRITEENABLE R+G, no blend | FFFFFF | FFFF80 | FFFF80 | FFFF80 |

Every case is exact, and V9XD9 is `Result=PASS`. The caps read
PrimitiveMiscCaps 108F2h, SrcBlendCaps 3FFFh, DestBlendCaps 23FFh.
V9XD32 (default run, DDI 7 and 8) is `Result=PASS` on the same HAL.

## Not covered

- No control run without the red/blue exchange. The shader rows pass
  with it; that they would fail without it is inferred from radeonsi,
  not measured.
- An A8R8G8B8 render target keeps no alpha here (written off, as
  before), so DESTALPHA reads 1 on it too, where Direct3D would read
  the stored alpha.
- Separate alpha blending (D3DRS_SEPARATEALPHABLENDENABLE) is not
  claimed and not drawn; the PS 3.0 list does not ask for it.
- DDI 8 programs on the Oland now get BLENDOP, the destination-alpha
  factors and COLORWRITEENABLE drawn if they set them unclaimed. No DX8
  title was run.
