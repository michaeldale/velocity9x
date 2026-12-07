# Pixel shader 3.0, slice 5d: dsx/dsy, texldl, texldd, v#[aL]

Date: 2026-12-06. Machine: the i5-4570 with the R7 250 (Oland), Windows 98
SE, DirectX 9.0c. Plan: the PS 3.0 step of
[`directx9c-shader-model-3.md`](../plans/directx9c-shader-model-3.md),
slice 5d. Evidence: [`docs/probe/ps30-lod-deriv-oland-2026-12-06/`](../probe/ps30-lod-deriv-oland-2026-12-06/).
Before it: [`2026-12-06-ps30-vpos-vface.md`](2026-12-06-ps30-vpos-vface.md).
Issue found on the way: [`2026-12-06-ddi9-managed-texture-one-level-in-vidmem.md`](../issues/2026-12-06-ddi9-managed-texture-one-level-in-vidmem.md).

## What changed

- **dsx and dsy.** GCN has no derivative instruction. Each channel goes to
  a scratch VGPR, two `ds_swizzle_b32` in quad mode fetch the right and
  left (or bottom and top) lane of the quad, and `v_sub_f32` takes the
  difference: the coarse derivative the interpreter takes. M0 is set to
  -1 first, as LLVM does for DS on GFX6 and 7. Results are staged, so the
  destination may be the source.
- **texldl and texldd.** `image_sample_l` with the level (src0.w) after
  the coordinates, a cube's after its face; `image_sample_d` with ds/dx,
  dt/dx, ds/dy, dt/dy (src2, src3) before them. texldd on a cube is
  refused: its gradients need the face transform.
- **v#[aL].** Each `loop` keeps aL in the sixth of its six flow SGPRs,
  the one 5b left unused: i#.y to start, i#.z added each turn, the outer
  loop's aL back after an inner one, a `rep` leaving it alone. A read is
  M0 = 4 aL (two `s_add_u32`; s_lshl's number differs on GCN 1 and 2), an
  `s_nop`, then `v_movrels_b32` from the input's channel. Allowed inside
  a loop, over the run of declared inputs whose VGPRs follow four apart
  (TEXCOORD0-7, COLOR0-1 in register order). An aL past the run reads
  whatever VGPRs follow; the registers page leaves that undefined.
- **Encoder and conversion.** `vi_shader.h` gains `image_sample_l` and
  `_d`, `v_movrels_b32` and `ds_swizzle_b32` as macros (no new exported
  functions). `cik_shader.c` passes `_l` and `_d` through, maps
  `v_movrels_b32` 37h to 43h, and moves `ds_swizzle_b32` from 3Dh at
  24:17 to 35h at 25:18. The numbers are LLVM's `.td` files; no LLVM
  bytes were taken for them.
- **gcn_sim** runs `ds_swizzle_b32` in quad mode (0 from a lane EXEC
  lacks), `v_movrels_b32`, and `image_sample_l` and `_d` with up to eight
  address VGPRs. The sampler model checks `_l`'s level and `_d`'s
  gradients against the interpreter's request.

## Host

59 programs match the interpreter, among them:
- dsx/dsy of inputs, swizzled, of a negated temporary, with partial masks
- texldl on a 2D and a cube sampler, with a sampler swizzle
- texldd with gradients from dsx/dsy and from constants
- v0[aL] in a loop, a rep inside it, an inner loop, the outer aL after it
- fxc's ps_3_0 for the new V9XD9 row

Refused: texldd on a cube, v0[aL] outside a loop. Eleven mutations are
each caught: dsx's left lane as its right, dsy taken along the row, a
cube's level over its face, ddx from src3, the coordinates swapped,
aL never stepped (step 0), not restored, M0 = 2 aL, a rep setting aL, aL
starting at z. One mutation first failed to compile and so proved
nothing; it was redone.

## Card

Under a measurement HAL claiming PS 3.0 (this tree plus the SWVP
measurement's caps, not in the tree), V9XD9's new `Sm3LodDeriv` row
draws `sm3_lod_deriv_hlsl.fx` as fxc compiles it. Its pixel shader
checks, in order: dsx/dsy of vPos and of the position against their
known steps; a loop over TEXCOORD0-3 through v0[aL] (sum 10); texldl at
level 2; texldd at level 1. The first wrong one picks the colour.

| Points | Read | Meaning |
|---|---|---|
| (16,16) (48,16) (16,48) (48,48) | FFFFFF00 | yellow, blue 00: texldl read red 0 |

- **dsx/dsy and v0[aL] pass on the card**: the row reaches texldl only
  when they do. The GCN 1 encodings of `ds_swizzle_b32` and
  `v_movrels_b32` run as intended on the Oland.
- **texldl read level 0.** The cause is the texture, not the
  instruction: the runtime places only the top level of the managed
  four-level texture in video memory. The issue record has the
  instrumented runs and the hypothesis killed on the way (a chain
  registry at CreateSurface, tried and reverted).
- texldd was not reached.
- Every other row passed under the claim.

The row now names the first wrong check and what the lookup read
(`Sm3LodFirstWrong`, `Sm3LodTexldlRed`), added after these runs.

## Not covered

- texldl and texldd on the card, until the issue is resolved.
- texldd on a cube.
- Derivatives inside dynamic flow control, where a lane EXEC lacks reads
  0 from the swizzle and the interpreter reads it anyway.

## State left

The 4570 runs a HAL built from this tree with no measurement code: PS
2.0 claimed, hash matched. V9XD9 passes there, with the four SM3 rows
skipped.
