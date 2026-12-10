# PS 2.0 drawn on the HD 4600, and claimed (step H4)

Date: 2026-12-10. Machine: the i5-4570 (W9QI5A83, HD 4600 8086:0412),
Windows 98 SE, DirectX 9.0c, desktop 1024 × 768 × 16. Plan:
[`haswell-ps20-ps30-pixel-shaders.md`](../plans/haswell-ps20-ps30-pixel-shaders.md),
H4. Evidence:
[`docs/probe/haswell-ps20-h4-2026-12-10/`](../probe/haswell-ps20-h4-2026-12-10/).

## What changed

**The workload** (`hsw_3d.c`). `struct v9x_hsw_ps11_draw` gains two
appended fields:
- `wide9`: the core's DirectX 9 wide vertex. That is 48 floats: sx sy
  sz rhw, v0, v1, t0-t7, the fog factor. It brings:
  - eleven attributes, SBE six units;
  - a 192-byte stride and thirteen vertex elements;
  - up to sixteen samplers (four sampler groups, seventeen binding
    entries);
  - a 52-dword VUE of four rows, so the VS URB takes two 8 KB units and
    HS, DS and GS start a unit later.
- `depth`: the kernel writes oDepth. 3DSTATE_WM then sets PS Computed
  Depth Mode (24:23 = 1).

Every caller that builds the PS 1.1 form sets both to 0.

**The kernel** (`hsw_ps20.c`):
- The register map moves up two registers, for the eleventh
  attribute's setup.
- Fog reads attribute 10, where the DirectX 9 vertex keeps the factor
  (PS 1.1's is specular alpha).
- `info.kill` is added.
- `v9x_intel_hsw_ps20_samplers` gives the draw the samplers a program
  sends to before it is built. The host test holds it equal to the
  build's `info.samplers` for every shader.

**The draw** (`d3d_hsw.c`, `v9x_d3d_hsw_draw_shader9`), as
`v9x_d3d_hsw_draw_shader` is for PS 1.1:
- **State.** The state layout `V9X_HSW_SHADE_PS20_*` holds the binding
  table, sixteen surface and sampler states, and the 16-register push
  block.
- **Samplers.** A sampler with no texture reads (0, 0, 0, 1). A 2.0
  program's dcl type must match the bound texture; volumes are refused.
  A 1.x stage is a cube by its texture.
- **Kernel cache.** The 2.0 kernels go in PS 1.1's 16 slots of 4 KB.
  Each takes as many consecutive slots as it needs: the host's matrix
  shader builds to 4,176 bytes, over one slot, because inputs are
  interpolated where they are read. A slot that is claimed ends every
  entry that overlapped it. The reserve, and with it the mini-VDD's,
  is unchanged.
- **Clipping.** A triangle spanning 8K is clipped by
  `v9x_r3d_clip_wide_floats` at 48 floats.
- **Claim.** The Haswell table's `draw_shader9` is set, so the core
  claims PS 2.0 at DDI 9.

## What was measured

The HAL alone was swapped by WININIT and `reset` over main a0d9f43f's
set, with each install hash-matched.

1. **Boot 449, oDepth draws still refused** (`V9XD9-depth-refused.TXT`).
   - The first PS 2.0 kernels on the card. V9XD9 reports
     PixelShaderVersion 2.0.
   - Ps20, Ps14, Ps13, Contexts and Vs20Outputs pass.
   - Depth fails only in its four shader-depth cases; the vertex-depth
     control passes.
   - So PLN of the eleven attributes, the push block, sixteen samplers'
     state, the sample message and the predicated write behave on the
     card as in the EU model.
2. **Boot 450, with computed depth** (`V9XD9.TXT`, HAL SHA-256
   DFF21AB5…):
   - V9XD9 `Result=PASS`. Every Depth case passes: reverse, no write,
     alternating behind and front.
   - Ps20, Ps14, Ps13, Contexts, Vs20Outputs, Draw, Scissor, Line9,
     Mip9 and Npot9 pass.
   - The rows Haswell does not claim (the 5f rows, Alpha9) skip; Point9
     is `PASS-PARTLY-NOT-CLAIMED` as before.
   - V9XD32 `Result=PASS`, T19 (PS 1.1 through DirectX 8) included.
   - The DX9 debug runtime (`V9XODS-debug-runtime.TXT`): "Hal SWVP device
     selected", "HalDevice Driver Style 8", no error. V9XD9 under it:
     `Result=PASS`. LoadDebugRuntime was set back to 0.

**Recalled inputs now met on the card.** The computed-depth bit's place
(Mesa's `GEN7_WM_COMPUTED_DEPTH_MODE_SHIFT`), and the source depth's
place after alpha in the SIMD8 write, both hold: every Depth case draws
right. Whether V9XD9's shaders use texldb, sincos or a cube is not read
here, so sample_b's message and SIN/COS's codes stay unmeasured.

## Not measured

- **A kernel spanning more than one slot on the card.** V9XD9's kernel
  sizes were not logged.
- **sample_b and SIN/COS on the card** (above).
- **3DMark 2001 SE at DDI 8 after the cache change.** Not run (3DMark
  left out at Michael's word). PS 1.1's single-slot claims now go
  through `v9x_d3d_hsw_ps_claim`; V9XD32 T19 passes on it.
- **A DirectX 9 game.**
- **Sandy Bridge and Ivy Bridge.** Their tables do not set
  `draw_shader9` (H6).
