# Gen3 PS 2.0, step G3b: ps_1_2-1_4 on the 2.0 path, on the host

Date: 2026-12-07. Plan: [`gen3-ps20-pixel-shaders.md`](../plans/gen3-ps20-pixel-shaders.md),
G3b. Host only; nothing ran on the netbook.

## Why

At DDI 9 the core sends ps_1_2-1_4 to the 2.0 table
(`v9x_d3d_ddi8_create_shaders`). ps_1_0 and 1_1 stay on Gen3's PS 1.1
path. A Gen3 that claims PS 2.0 will be handed 1.2-1.4 programs, so
`i9xx_ps20.c` lowers them too, from the same instruction list, held to
the same interpreter's 1.x rules.

## What changed

**Constants.** 1.x reads c0-c7 only, so C8-C31 are the lowering's own:
- C8 + N: stage N's bump matrix.
- C16: (0.5, 2, 4, 8).
- C17: (0.25, 0.125, max1x, −max1x).
- C18 + N: stage N's luminance.

c0-c7 are held to [−1, 1] in the block, since nothing writes them. 2.0
had no constants to spare; 1.x has 24, so none of 2.0's constant
pressure applies. `v9x_i9xx_ps20_constants` now takes the stages and
max1x. The desc carries the cube and projected masks and max1x.

**Registers.**
- r0-r5 are R0-R5.
- At 1.2 and 1.3, t N is R6 + N (the texture register stage N writes)
  and its coordinate set is T N. At 1.4, t N is T N.
- R10 holds texm3x2 and texm3x3's rows; R11 holds a co-issued pair's
  first result until the second has read its sources.
- Stage N samples on unit N. The sampler is CUBE where the stage is a
  cube, VOLUME for a three-coordinate lookup on one that is not, else
  2D. A two-coordinate lookup on a cube is refused (texbem on a cube).

**The rules**, each the interpreter's:
- Source modifiers: _bias, _bx2, 1−, _x2 and the negated forms, into
  U0-U2 from C16.
- Every arithmetic result is shifted (_x2 to _d8), then saturated or
  held to [−max1x, max1x] through U3. That is two instructions more than
  a 2.0 instruction costs.
- cnd: `0.5 − src0 ≥ 0` picks src2.
- bem: src0 plus stage N's matrix times src1's r and g.
- 1.4's phase marker zeroes the alpha of every temporary written so far.
- r0 goes to oC.

**Texture instructions.**
- 1.2 and 1.3: tex (TEXLDP on a projected stage), texcoord, texkill of
  the set, texbem and texbeml (projected u and v; luminance on rgb),
  texreg2ar, gb and rgb, texdp3 and texdp3tex, texm3x2pad, tex and
  depth, texm3x3pad, texm3x3, tex, spec and vspec (the reflection
  2 (N.E) / (N.N) N − E).
- 1.4: texld and texcrd with _dz and _dw, texkill, texdepth.

**Not followed:** texm3x2depth and texdepth make the depth 1 where the
divisor is 0; here the reciprocal's infinity goes through instead.

**One fault the encoder caught.** texbeml's luminance scale was first
computed in a U register before its lookup. U registers do not keep
their values across the phase that a dependent lookup starts, and the
encoder refused the program. The scale is now in R15.

## Host

`test_i9xx_ps20` takes `test_vi_ps20`'s 1.x set as 1.2-1.4 programs,
with the same stage setups. That is sixteen programs (arithmetic and
every modifier, texture with _dz and _dw across the phase, bem, the
hold, a co-issued pair, a cube with texkill and texdepth, and every
1.2-1.3 texture instruction) and one refusal (texbem on a cube).

- All sixteen failed before the lowering.
- The shared texel no longer reads z: the interpreter's 1.x 2D lookups
  zero it, and a 2D sampler ignores it.

**Mutations, each caught:**
- the hold doubled;
- co-issue without the hold (refused rather than mis-drawn);
- the phase leaving alpha;
- cnd's arms swapped;
- _bias added, not subtracted;
- texbem's matrix halves swapped;
- spec not doubled;
- constants held to [−1, 4].

Three first attempts proved nothing and were redone: two did not
compile, and one (a saturated move of zero) changed nothing.

`run-checks.ps1` passed.

## Not covered

- **ps_1_0 and 1_1 on this path.** They stay on `i9xx_ps11.c`.
- **Instruction counts.** Real 1.4 programs near their limits, with
  the hold's two extra instructions per arithmetic op, may pass 64 and
  be refused. Not measured.
- **The hardware.** As G2 and G3a.
