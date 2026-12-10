# The rest of ps_2_0 as Haswell EU kernels, on the host (step H3a)

Date: 2026-12-10. Host only; nothing ran on the HD 4600. Plan:
[`haswell-ps20-ps30-pixel-shaders.md`](../plans/haswell-ps20-ps30-pixel-shaders.md),
H3, cut in two as Gen3's G3 was: H3a the rest of ps_2_0 (this), H3b
ps_1_2-1_4. Follows
[`2026-12-10-haswell-ps20-straight-line.md`](2026-12-10-haswell-ps20-straight-line.md).

## What was built

`hsw_ps20.c` now lowers all of ps_2_0:

- **texldb**: "sample_b" with the bias (w) in the first parameter register
  and u, v (r) after it.
- **Cube and volume samplers**: u, v, r. A cube's are divided by their
  largest magnitude first, as `hsw_ps11.c`'s cubes were when the 4570
  sampled them (V9XHSWMM /ps11:1 and :3). texldp divides every
  coordinate by w, as the interpreter does.
- **The expansions:**
  - lrp as (s1 - s2) s0 + s2;
  - pow by the EU's POW on |x|, with anything to the power 0 made 1;
  - nrm by RSQ of the dot product, held to FLT_MAX for a zero vector;
  - crs by components, with w 0;
  - sincos by the EU's COS and SIN (the series constants in src1 and src2
    are not read);
  - m4x4, m4x3, m3x4, m3x3, m3x2 as a dot product a row.
- **oDepth**: its x, saturated under _sat, in g116 after the colour; the
  render target write is five registers, and the kernel's info says so
  for H4, which must also set the pixel shader's computed-depth mode.
- **Math sources are always a plain register.** An immediate, a
  constant's scalar region or a source modifier is moved to one first
  (one mov). The Gen7.5 extended math unit's region and modifier rules
  were not read here, and H2's kernels passed both straight in.
- The model gains SIN and COS and reports each sampler send's message
  type to the test; the encoder header gains `V9X_HSW_SAMPLE`,
  `V9X_HSW_SAMPLE_B`, `V9X_HSW_EU_MATH_SIN` and `_COS`.

## Recalled, not measured

These are inputs to the kernels, from memory of Mesa's i965 backend, not
read in the PRM here and not run on the HD 4600. H4 is where they meet
the card:

- sample_b is message type 1, its bias before the coordinates.
- SIN and COS are math functions 6 and 7.
- The SIMD8 render target write carries the source depth in the register
  after alpha, with no oMask before it.

## What was measured

`test_intel_hsw_ps20.c` (H2's harness: eight pixels in the EU model,
held to the shared interpreter within 2e-4):

- **Seven more shaders match:**
  - texldb, then a texld on the same sampler;
  - a cube by texld, texldp and texldb, and a volume, in one shader;
  - test_i9xx_ps20.c's lrp, pow, nrm and crs;
  - the edges: pow(0, 0) = 1, pow(0, 2) = 0, nrm of a zero vector, crs
    into w;
  - sincos;
  - every matrix form, from constants and from temporaries;
  - oDepth after a texkill.
- **The texel function sees what was sent:**
  - texldb's bias moves alpha, so the wrong parameter order shows.
  - A cube's r and a volume's r count.
  - The model refuses a cube direction whose largest magnitude is not 1.
    Without that check, dropping the kernel's normalisation would not
    show, since the texel function normalises on both sides.
- **Planted bugs, eight, each caught:**
  - the bias after the coordinates;
  - a cube not normalised;
  - pow(x, 0) not 1;
  - nrm's FLT_MAX hold gone;
  - crs's terms swapped;
  - matrix rows from the wrong register;
  - oDepth left out of the write;
  - sin and cos swapped.

  A ninth attempt, dropping oDepth by not using the flag, did not
  compile, and was redone in a form that did.
- Still refused: oC1-oC3, ps_1_x (H3b), ps_3_0 (H5).
- `build-host.ps1` and `run-checks.ps1` pass.

## Not measured

- Anything on the HD 4600 (H4).
- The EU's precision for SIN, COS and POW: the model computes them in
  double.
- Level of detail and the bias's effect on it: neither side computes a
  level.
