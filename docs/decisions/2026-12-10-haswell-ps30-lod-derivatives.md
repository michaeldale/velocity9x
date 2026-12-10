# ps_3_0 texldl, texldd, dsx/dsy and v#[aL] on Haswell, on the host (H5d)

Date: 2026-12-10. Host only; nothing ran on the HD 4600. Plan:
[`haswell-ps20-ps30-pixel-shaders.md`](../plans/haswell-ps20-ps30-pixel-shaders.md),
H5d. The Oland's slice 5d, whose shaders this takes, is recorded with
[`2026-12-06-ps30-flow-control.md`](2026-12-06-ps30-flow-control.md).

## What changed

`hsw_ps20.c`. Every encoding below is recalled from Mesa's Gen7 backend;
none of it was read in the PRM.

**dsx and dsy** (`v9x_hsw_ps20_derivative`) are "fine" derivatives within
each 2x2 subspan, as the interpreter computes them. Each component is
first copied into a work register, then:
- dsx: an Align1 `add(8)` of `WORK.1<2;2,0>` and `-WORK.0<2;2,0>`, so
  each row's right pixel less its left;
- dsy: an Align16 `add(8)` of `WORK<4>.zwzw` and `-WORK<4>.xyxy`, so each
  subspan's lower pair less its upper pair.

**texldl** sends `sample_l` (message type 2) with the level, src0.w,
before u v r, as texldb sends its bias. It works on 2D, cube and volume
samplers.

**texldd** sends `sample_d` (type 4) with u du/dx du/dy v dv/dx dv/dy.
- The gradients are src2 and src3.
- 2D samplers only. Cubes and volumes are refused, as on the Oland: a
  cube's gradients need its own transform, and a volume would need r's
  two more.
- The six-register payload uses g94-g99, which nothing holds across a
  send. Parameter j goes through source slot j, whose register is
  parameter j's own, so an interpolated input lands where it is sent.

`v9x_hsw_ps20_send` now takes the message type in place of a "biased"
flag. For sample and sample_b it produces the same payload, length and
descriptor as before.

**aL**:
- Each `loop` keeps its aL as a float in g125, in the dword of its
  nesting level (beside its count in g121).
- aL is set to i#.y at the loop and gets i#.z added at each end. A `rep`
  leaves it alone.
- Start and step come from the i# the kernel is built for (H5b).

**v#[aL]** (`v9x_hsw_ps20_indexed`): aL is uniform, so each declared
input k is a candidate.
- For each, a `cmp.z` of aL against k − index, then a `pln` predicated
  on the result.
- An index that lands on no declared input reads 0, as the interpreter's
  index outside its file.
- Outside a loop, it is refused.

Other changes:
- The draw's sampler mask (`v9x_intel_hsw_ps20_samplers`) counts texldl
  and texldd.
- `intel_hsw_eu.h` names `V9X_HSW_SAMPLE_L` and `V9X_HSW_SAMPLE_D`.
- The EU model's sampler takes up to nine parameters.

## What was measured

`test_intel_hsw_ps20.c`, eight pixels (two subspans) in the EU model
against the shared interpreter.
- **Lookups that differ show.** The test texel moves alpha by the
  level-of-detail kind times its value (bias 1, level 2, gradients 3).
  Gradients enter through test_vi_ps20.c's weighted sum.
- **Each send's layout is checked.** The model's sampler requires six
  parameters for sample_d on a 2D sampler, and the level first for
  sample_l.

These match:
- the Oland's 5d shaders:
  - dsx/dsy of inputs, swizzled, and of a product with a modifier and a
    partial mask;
  - texldl on 2D and on a cube, with a sampler swizzle;
  - texldd with gradients from dsx/dsy and from constants;
  - texldl on a volume;
  - v#[aL] in a loop with a rep inside, an inner loop with its own aL,
    and the outer aL again after it;
- H5a's texldl shader, until now a refusal;
- fxc's ps_3_0 for V9XD9's Sm3LodDeriv row (c0 64, i0 four from 0).

Refused, as on the Oland: texldd on a volume, texldd on a cube, and
v#[aL] outside a loop.

Planted bugs, all caught:

| Bug | FAIL lines |
|---|---|
| dsx reading two pixels along | 40 |
| dsx coarse (`<4;4,0>`) | 8 |
| dsy inverted | 40 |
| dsy coarse (`.zzzz − .xxxx`) | 8 |
| texldl sent as sample_b | 31 |
| texldd's du/dx and du/dy swapped | 16 |
| texldd gradients from the other axis | 8 |
| aL's step not added | 32 |
| aL starting at 0 | 16 |
| v#[aL] one register along | 32 |
| aL taken from a rep | 32 |
| texldl's level from z | 48 |

`build-host.ps1` and `run-checks.ps1` pass.

## Not covered

- **The card.**
  - The sample_l and sample_d layouts, the Align16 dsy and the derivative
    regions are recalled.
  - V9XD9's Sm3LodDeriv row checks them in the measurement run after H5e.
  - The model computes no implicit level of detail, so only explicit
    levels and gradients are told apart.
- **Helper pixels.** The model runs all eight channels. On the card,
  pixels outside the primitive run as helpers, and derivatives depend on
  them. That is untested until the card run.
- **No card run for this slice.** The 2.0 and 1.x kernels come out as
  before (the send's refactor keeps their payload and descriptor). 3.0
  is not claimed.
