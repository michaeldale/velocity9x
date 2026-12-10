# ps_1_2-1_4 as Haswell EU kernels on the 2.0 path, on the host (step H3b)

Date: 2026-12-10. Host only; nothing ran on the HD 4600. Plan:
[`haswell-ps20-ps30-pixel-shaders.md`](../plans/haswell-ps20-ps30-pixel-shaders.md),
H3b. Gen3's equivalent, whose shaders and rules this follows:
[`2026-12-07-gen3-ps1x-on-the-2-0-path.md`](2026-12-07-gen3-ps1x-on-the-2-0-path.md).

## Why

At DDI 9 the core sends ps_1_2-1_4 to the 2.0 table. ps_1_0 and 1_1
stay on `hsw_ps11.c`. Once Haswell claims PS 2.0 (H4) it will be handed
1.2-1.4 programs, so `hsw_ps20.c` lowers them from the same instruction
list, held to the shared interpreter's 1.x rules.

## What changed

**Registers.** 1.x uses r0-r5, so r6-r11's registers are the 1.x
lowering's own:
- at 1.2 and 1.3, the texture registers t0-t3 (what stage N's texture
  instruction wrote), coordinate set N interpolated for stage N;
- the texm3x2/3x3 pad rows;
- a co-issued pair's first result until the second has read its
  sources.

At 1.4, t0-t5 are the sets. Stage N samples on sampler N.

**Constants.** c0-c7 are held to [-1, 1] in the push block, since
nothing writes them. Stage N's bump matrix is at C8 + N and its
luminance scale and offset at C16 + N. Gen3 also kept 0.5, 2, 4, 8 and
max1x in constants, for want of immediates; the EU takes them as
immediates. `v9x_intel_hsw_ps20_constants` now takes the stages; the
desc carries the cube and projected masks and max1x.

**The rules**, each the interpreter's:
- the source modifiers _bias, _bx2, 1-, _x2 and their negations,
  computed into the source slot;
- every arithmetic result shifted (_x2 to _d8), then saturated or held
  to [-max1x, max1x], a NaN to the low end;
- cnd picks src1 where src0 > 0.5;
- bem adds stage N's matrix times src1's r and g;
- 1.4's phase zeroes r0-r5's alpha;
- r0 goes to oC0.

**Texture instructions.**
- 1.2 and 1.3:
  - tex (u and v over w on a projected stage; a cube's three);
  - texcoord, clamped, w 1;
  - texkill of the set;
  - texbem and texbeml (luminance on rgb);
  - texreg2ar, gb and rgb;
  - texdp3 and texdp3tex;
  - texm3x2pad, tex and depth;
  - texm3x3pad, texm3x3, tex, spec and vspec.

  A three-coordinate lookup on a stage that is not a cube is a volume's.
- 1.4: texld and texcrd with _dz and _dw; texkill; texdepth.
- Unlike Gen3, the interpreter's "1 where the divisor is 0" for
  texm3x2depth, texdepth, _dz and _dw is followed.

**Refused** as Gen3 refuses: a two-coordinate lookup on a cube stage
(texbem, texbeml, texreg2ar, texreg2gb, texdp3tex, texm3x2tex). Also
refused: vspec below stage 2, and a co-issued texture instruction.

## What was measured

`test_intel_hsw_ps20.c` takes `test_i9xx_ps20.c`'s 1.x set unchanged,
with its stage setups, held to the interpreter within 2e-4 in the EU
model on eight pixels:

- **Eighteen programs match:**
  - Gen3's sixteen;
  - texm3x3tex again on a volume stage;
  - a new one dividing by zero (texcrd _dz of a zero z, texdepth of a
    zero r5.g).
- **Refused:** texbem on a cube stage, and a ps_1_1 program.
- The model treats a non-cube three-coordinate lookup as a volume's only
  for these 1.x runs; the 2.0 runs keep their exact sampler types.
- **Planted bugs, ten, each caught:**
  - the hold doubled;
  - a co-issued pair's first result written before the second reads;
  - the phase zeroing z instead of alpha;
  - cnd's arms swapped;
  - _bias added, not subtracted;
  - texbem's matrix halves swapped;
  - spec not doubled;
  - constants held to [-1, 4];
  - a 1.2 t# read as its coordinate set;
  - a zero divisor giving 0 instead of 1.

  The last was not caught until the divide-by-zero shader was added; one
  first attempt (cnd) edited the wrong line and was redone.
- `build-host.ps1` and `run-checks.ps1` pass.

## Not covered

- The hardware, as H2 and H3a.
- Real 1.x programs' sizes: kernels have no slot limit here, but H4's
  kernel region does.
- ps_1_0 and 1_1 on this path: they stay on `hsw_ps11.c`.
