# PS 3.0 caps, slice 5f3: anisotropy, border colour, mirror-once, U and V apart

Date: 2026-12-07. Machine: the i5-4570 with the R7 250 (Oland), Windows 98
SE, DirectX 9.0c. Plan: [`directx9c-shader-model-3.md`](../plans/directx9c-shader-model-3.md),
5f3. Before it: [`2026-12-07-ps30-caps-5f2-bias.md`](2026-12-07-ps30-caps-5f2-bias.md).
Evidence: [`docs/probe/sampler9-oland-2026-12-07/`](../probe/sampler9-oland-2026-12-07/).

5f3 as first planned also held 4K textures, 8K repeat,
TEXREPEATNOTSCALEDBYSIZE and PROJECTED. These are now slice 5f3b. 4096
needs 13 mip levels, and the layout stops at 12
(`V9X_VI_MIP_LEVELS_MAX`); the 2048 side limit dates from the first
Carrizo bring-up and records no reason.

## What changed

- **States.** Kept for every sampler a shader reads, and for stages 0
  and 1:
  - D3DTSS_BORDERCOLOR (15) and MAXANISOTROPY (21) in each shader
    stage's `V9X_D3D_PS_STAGE`. Defaults are transparent black and 1.
  - Stage 0's ADDRESSU and ADDRESSV apart. The combined
    `texture_address` stays as it was for every other engine.
  - Stages 0 and 1's MAXANISOTROPY, and stage 1's own BORDERCOLOR.
- **`V9X_R3D_TEXTURE` gains three fields.** `address_u` and `address_v`
  (WRAP to MIRRORONCE, 0 meaning the combined address) and
  `anisotropy` (the ratio when the minification filter is ANISOTROPIC,
  else 0). Its `border` is now the stage's own colour on the shader
  path, where it used to be the context's shared one.
- **The GCN map:**
  - each axis's mode, with BORDER and MIRRORONCE now drawn (BORDER was
    refused before);
  - the ratio as MAX_ANISO_RATIO (the largest power of two at or
    below it, 16× the most);
  - a border colour of transparent black, opaque black or opaque white
    as its preset BORDER_COLOR_TYPE, and any other as REGISTER.
- **Registers** (`vi_3d.c`, Mesa's sid.h). Word 0 of the S# holds
  CLAMP_X/Y/Z, with MIRROR_ONCE_LAST_TEXEL and CLAMP_BORDER added, and
  the anisotropy fields. Word 2 holds the aniso XY filters, and word 3
  BORDER_COLOR_PTR and BORDER_COLOR_TYPE. TA_BC_BASE_ADDR (A020h) is
  written for a draw with a table. Anisotropy follows radeonsi:
  MAX_ANISO_RATIO, ANISO_THRESHOLD at half of it, ANISO_BIAS at it,
  and ANISO_POINT or ANISO_BILINEAR in both XY filters.
- **The border table** (`d3d_vi.c`). One 16-byte entry (four floats)
  for each unit or sampler n, which its S# names with PTR n. It goes
  into the arena with the batch, so it is 256-aligned, and the draw
  points TA_BC_BASE_ADDR at it. Fixed-function draws rebuild their two
  entries at `put_program` from the colours the units kept; the shader
  paths build and copy theirs per chunk.
- **Caps at DDI 9** for an engine with the new `V9X_D3D_DX9_SAMPLER`
  bit (the Oland's): D3DPRASTERCAPS_ANISOTROPY, MINFANISOTROPIC,
  MaxAnisotropy 16, and the BORDER, INDEPENDENTUV and MIRRORONCE
  address caps. They read RasterCaps 07422190h, TextureFilterCaps
  03030700h, TextureAddressCaps 3Fh and MaxAnisotropy 10h.

No new exported function. Appended fields only.

## Host

- `test_d3d_ps`: a stage keeps BORDERCOLOR and MAXANISOTROPY, and a
  reset gives transparent black and 1.
- `test_d3d_state`: the per-axis address and the anisotropy route, and
  an undefined axis is 0.
- `test_d3d_vi_map`: the modes per axis, the split only when they
  differ, the ratio codes, the three presets and REGISTER, no border
  without a bordered axis, and an address past MIRRORONCE refused.
- `test_vi_3d`: the S# words and TA_BC_BASE_ADDR.
- Two old tests that asserted the previous refusals (address 3 to the
  builder, BORDER to the map) were moved to the new boundary.
- A mutation that mapped CLAMP_BORDER as CLAMP_LAST_TEXEL was caught.

## Card

V9XD9's new Sampler9 row uses a 4 × 4 texture, red on the left half and
green on the right, over a quad whose coordinates run from −1 to 2. It
reads four points: inside, U before 0, V before 0, and the corner. Each
case runs through a ps_2_0 texld and through fixed function:

| Case | Expected |
|---|---|
| Border, U and V, FF2060A0 | inside red; U before 0, V before 0 and the corner FF2060A0 |
| White border (the preset) | corner white |
| MIRRORONCE | U before 0 red (u 0.25), corner green (u 0.77) |
| WRAP, the control | U before 0 green, corner red |
| U WRAP, V BORDER | U before 0 green, V before 0 FF2060A0 |
| 16× anisotropic over CLAMP | inside red |

### The first build: border entries in memory order, killed

The table held each colour in the texture's memory order (B G R A), on
the guess that the sampler applies the T#'s swizzle to the border as to
texels.
- **Fixed function** passed every case.
- **The shader path** drew the border A06020h for 2060A0h: red and blue
  exchanged (`V9XD9-memory-order-border.TXT`).

So the sampler returns an entry as it stands, after the swizzle has
applied, in the order the unit's lookups give. A shader's T#s read
R G B A (`texture_rgba`), and the fixed-function PS's read memory
order. The entry now follows the unit.

### After the fix

All 12 cases pass on both paths, Blend9 and Bias9 still pass, and V9XD9
is `Result=PASS`. V9XD32 is `Result=PASS` on the same HAL.

## Not covered

- **Anisotropy's quality.** The row's quad is not oblique and is
  magnified, so it shows only that the 16× S# draws as point would.
  Whether the hardware filters anisotropically is not measured.
- **A border on a signed or DXT texture**, and on stage 1 of a
  two-unit fixed-function draw. The table's entry 1 is built, but no
  row reads it.
- **Two-unit draws with U and V apart.** `describe_unit1` still
  refuses a stage 1 whose U and V differ, as before.
- **Other engines' shader samplers** now get the stage's own border
  colour where they got stage 0's. No other engine claims BORDER at
  DDI 9; this was not run on one.
