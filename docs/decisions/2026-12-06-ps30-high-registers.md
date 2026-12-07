# Pixel shader 3.0, slice 5e: c32-c223 and r12-r31

Date: 2026-12-06. Machine: the i5-4570 with the R7 250 (Oland), Windows 98
SE, DirectX 9.0c. Plan: the PS 3.0 step of
[`directx9c-shader-model-3.md`](../plans/directx9c-shader-model-3.md),
slice 5e. Evidence: [`docs/probe/ps30-high-regs-oland-2026-12-06/`](../probe/ps30-high-regs-oland-2026-12-06/).
Before it: [`2026-12-06-ps30-lod-deriv-rel.md`](2026-12-06-ps30-lod-deriv-rel.md).

## What changed

- **c32-c223.** The constant table gains a HIGH block after the base
  table, c32-c223 at 4 dwords each. A 3.0 program that reads or defines
  any of them reports `info->table_dwords` = `TABLE30_DWORDS` (1212); the
  others keep 444, and the engine copies only what the program reads.
  The block sits past an SMRD's 1020-byte reach from either base on GCN
  1, so every load of a high constant computes its address
  (`s_add_u32`/`s_addc_u32` from s0:s1 into an SGPR pair) and loads with
  offset 0. A program reading any high constant windows all its
  constants: 192 cannot be preloaded.
- **r12-r31.** Four VGPRs each, above every fixed VGPR (from v127). A
  program allocates as far as its highest temporary: 127 VGPRs up to
  r11, 207 with r31. Programs without them keep their allocation.
- **The core** keeps c0-c223 per context (`V9X_D3D_PS9_CONSTANTS` 224,
  `V9X_R3D_SHADER9_CONSTANTS` 224): 3.5 KiB a context, 56 KiB for 16.
- c224 and r32 never reach the lowering: `v9x_sm_parse` refuses them.

## Host

- 65 programs match the interpreter, among them high constants by
  several instructions, a def, an m4x4's rows c200-c203, inside a rep,
  beside low ones; more distinct high constants than windows; r11-r31
  each from the last; r12 alone (VGPRs 131); fxc's ps_3_0 for the new
  row; the hand tokens for the other.
- The model's memory is bounded by `info->table_dwords`, so a program
  that reads the HIGH block without saying so stops the model.
- Four mutations caught: the HIGH block a register on, r12 up over r0
  up, the address from the descriptors' start, a high-reading program
  sent down the preloading path.
- `test_d3d_ps9`: c222-c223 kept, c224 dropped, c32 kept.

## Card

Under a measurement HAL claiming PS 3.0 (this tree plus the SWVP
measurement's caps, not in the tree), two new V9XD9 rows:

| Row | Program | Read | Expected |
|---|---|---|---|
| Sm3Constants | `sm3_high_constants.fx` (fxc): every fifth of c0-c220 summed, c223 read, all 224 set by the application | FF00FF00 x 4 | green |
| Sm3Constants, smallest | hand `mov oC0, c40` | FF00FF00 | green |
| Sm3Temps | hand chain r11-r31 from TEXCOORD0 | FFD3A4A0 | D3 A4 A0 (0.829, 0.643, 0.629), worked out by the row |

Every other row passed under the claim except `Sm3LodDeriv`'s texldl
(the managed-texture issue of slice 5d). `ps9-summary` reached 60
triangles, none dropped.

## Hypotheses killed on the way

The first runs drew nothing for Sm3Constants (the target left magenta,
the triangles counted as drawn). An instrumented HAL showed the kernel
built as expected (96 SGPRs, 127 VGPRs, table 1212 dwords, 503 words).

1. **The address pair at s94-s95 meets VCC**, which GCN may keep at the
   top of a wave's SGPRs. Moved into the ordinary pool; no change. The
   move is kept: a high-constant program no longer claims all 96 SGPRs.
2. **Any high-constant program fails.** `mov oC0, c40` behind
   `sm3_vs_outputs.fx`'s vertex shader drew green.

The cause was the probe: the effect binds `Table` to c0 for both
shaders, so fxc put the vs_3_0's `WorldViewProj` at c224
(`fxc-high-constants-vs-registers.TXT`) while the row set c0-c3; every
vertex landed on the origin. The row now sets the identity at c224 too.

One run stopped at V9XD9's first stage (`direct3dcreate9`) and held
V9XD9.EXE open; after a reset the next ran through. Not explained, not
seen again.

## Not covered

- Programs longer than the core's 160 parsed instructions: ps_3_0 allows
  512 slots, the measurement caps claim 512, and the core refuses a
  longer program at create. `sm3_constants.fx` (about 234) is one. Owed
  before the claim (5f).
- Whether flow control nested deep enough to reach the top SGPRs
  (s94-s95) misbehaves: hypothesis 1 says the address pair there did not
  matter, but the pair was idle between its write and the load.

## State left

The 4570 runs a HAL built from this tree with no measurement code: PS
2.0 claimed, hash matched. V9XD9 passes there, with the six SM3 rows
skipped.
