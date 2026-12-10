# ps_3_0 straight-line on Haswell, inputs by semantic, on the host (H5a)

Date: 2026-12-10. Host only; nothing ran on the HD 4600. Plan:
[`haswell-ps20-ps30-pixel-shaders.md`](../plans/haswell-ps20-ps30-pixel-shaders.md),
H5a. The Oland's equivalent, whose shaders and harness this follows:
[`2026-12-06-ps30-straight-line.md`](2026-12-06-ps30-straight-line.md).

## What changed

- `hsw_ps20.c` takes ps_3_0 programs within 2.0's instructions and
  registers: r0-r11, c0-c31, texld, oC0, oDepth.
- **Inputs by semantic.** Each v0-v9 is read from the setup attribute its
  dcl's semantic names: COLORk is attribute k, TEXCOORDk is 2 + k. Those
  are the slots the core already fills by semantic for a 3.0 program, the
  Oland's slice 5a.
- **Refused in this slice**, so never mistranslated:
  - another semantic, or an input with no dcl;
  - t# at 3.0;
  - r12 and up, c32 and up (H5e);
  - flow control and predication (H5b);
  - vPos and vFace (H5c);
  - texldl, texldd, dsx and dsy (H5d).

## What was measured

`test_intel_hsw_ps20.c` feeds the interpreter, which reads 3.0 inputs by
register, from each dcl's semantic, as `test_vi_ps20.c` does:

- **Two shaders match**, both the Oland's:
  - inputs out of semantic order in the registers (v0 TEXCOORD3, v1
    COLOR1, v2 TEXCOORD0, v5 COLOR0);
  - a lookup through v3, a cmp, and oDepth from an input.
- **Five are refused:** NORMAL, an undeclared input, r12, c32, texldl.
- **Planted bugs, three, each caught:**
  - COLOR and TEXCOORD swapped in the map;
  - inputs read by register number;
  - TEXCOORD's index off by one.
- `build-host.ps1` passes.

## Not covered

- **The card.** The caps claim PS 2.0, so a ps_3_0 cannot be created on
  the HD 4600 yet. As on the Oland, the SM3 rows run under a measurement
  HAL claiming PS 3.0, once H5a-H5e are on the host.
- **Fog under a ps_3_0.** The core applies its fog after the shader when
  the state asks, as on the Oland; whether DirectX 9 does is unchecked.
