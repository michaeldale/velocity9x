# ps_3_0 on Haswell: the two failing rows explained, vPos fixed, and kernels that fit 512 slots (H5e3)

Date: 2026-12-11. The 4570 (HD 4600), boots 457-460. Plan:
[`haswell-ps20-ps30-pixel-shaders.md`](../plans/haswell-ps20-ps30-pixel-shaders.md),
H5e3. Evidence:
[`docs/probe/haswell-ps30-h5e3-2026-12-11/`](../probe/haswell-ps30-h5e3-2026-12-11/).
Before:
[`2026-12-10-haswell-ps30-pulled-constants-and-card.md`](2026-12-10-haswell-ps30-pulled-constants-and-card.md),
where Sm3LodDeriv and Sm3Temps failed unexplained and the 512-slot
Sm3Long kernel was too large.

## Sm3Temps: the row's tolerance, not the kernel

The 4570's back buffer is R5G6B5 (format 17h in every row's log). The
row's colour, worked out exactly, is (0.8292, 0.6427, 0.6292). Rounded to
the nearest 5- and 6-bit level that is R 25.70 → 26, G 40.49 → 40,
B 19.50 → 20, which d9_pixel reads back as D0A0A0: the card's pixel,
exactly. The row held each channel to ±0.01, narrower than a 5-bit step
(1/31), and judged the level by x / 255 though d9_pixel expands by
shifting (26 reads D0h, 0.816, not 0.839).

`d9_channel_near` now takes the channel and allows 0.01 or one of that
channel's steps, whichever is wider, judged from the level's top bits.
Sm3Temps passes on the same pixel (run 1). The earlier hypotheses (a
different TEXCOORD0 z or w, the last add dropped, r12 read as another
temporary) were all wrong; the kernel was right.

## Sm3LodDeriv: vPos's offsets within a subspan

The row reports only that one of its five derivative checks failed. Two
hand-assembled probes (`d3d9_probe_sm3_asm.h`) write the derivatives out,
read at all eight pixels of one SIMD8 dispatch (x 16-19, y 16-17):

| Probe | Wants (r, g, b) | Run 1 (boot 457) |
|---|---|---|
| Sm3DerivInput: dsx(t.x)·8, dsy(t.y)·8, dsy(t.x)·8, + 0.5 | 0.75, 0.25, 0.5 | B84080 = 0.742, 0.254, 0.516: PASS |
| Sm3DerivVpos: dsx(vPos.x)/4, dsy(vPos.y)/4, dsx(vPos.y)/4, + 0.5 | 0.75, 0.75, 0.5 | 8080B8 = 0.516, 0.508, 0.742: FAIL |

dsx and dsy are right: an interpolated input's derivatives come out right,
which also shows the channel order within a subspan is (x, y) (x+1, y)
(x, y+1) (x+1, y+1). vPos is wrong: across a subspan x does not change and
y does. So x carries the (0, 0, 1, 1) offsets and y (0, 1, 0, 1), each the
other's. Sm3VposVface passed because it read only even pixels, each
subspan's upper-left, where both offsets are 0.

The kernel made vPos with `add(8) g122:D g1.4<2;4,0>:UW 0x10101010:V`, a
D destination. Mesa's form has a UW destination. With
`add(8) g98:UW ... :V` then `mov(8) g122:F g98:UW` (run 2, boot 458) the
probe reads B8BC80 (0.742, 0.746, 0.516): PASS, and the whole Sm3LodDeriv
row passes. That run is also the first card evidence for the rest of
H5d: v0[aL], texldl through sample_l, texldd through sample_d.

What the EU does with a V immediate into a D destination is not known; one
reading that fits the pixels is that it takes every other nibble. The
model (`hsw_eu_sim.c`) now refuses a V immediate unless the destination
is a word type. That failed eight host checks (every vPos user) before
the fix and none after. It also models word destinations, which it
had not.

Sm3VposVface now reads each of a subspan's four places on its left half.

## Kernel size: 46,484 dwords down to 11,724

The 512-slot program (V9XD9's generated Sm3Long: 499 `mad r(n), r(n+1).yzwx,
c_k, v0` over c1-c223) lowered to about 23 instructions a slot. Five
changes to the 2.0/3.0 lowering (`hsw_ps20.c`); 1.x keeps its form:

1. **Results in place.** An instruction that is unpredicated,
   unsaturated, into a temporary or oC0, and reads no register of its
   destination computes there; the G_RESULT copy is kept for the rest.
   Registers, not numbers, are compared: by live range two temporaries
   can share one.
2. **Pulled constants read where the ld put them** when the instruction
   reads no other pulled constant (nothing in arithmetic sends, so the
   answer registers stay).
3. **The ld's zero lod and v kept** from one pull to the next until a
   send, flow instruction, loop top or lookup.
4. **Inputs kept.** The arithmetic loop's operands are all one channel's,
   so there each takes any source register no other operand of that
   channel holds. An input prefers its lane's register and records what it
   holds there. v0.x-w then stay in g94-g97 from one instruction to the
   next. Elsewhere an operand keeps g94 + its slot, as before, and is
   reused only when that register still holds it. Every record goes at a
   send, a flow instruction, a loop's top and a lookup's start.
5. **The EU's three-source mad** (Align16, SIMD8 as two vec4s, RepCtrl
   for a push constant's one dword) when all three operands are
   registers. The addend is src0: `mad` computes src0 + src1·src2. That is
   recalled from Mesa (its ffma passes the addend first), not read in the
   PRM.

| Program | H5e2 | H5e3 |
|---|---|---|
| V9XD9's 512-slot Sm3Long | 46,484 dwords (refused) | 11,724 (fits 16,352) |
| fxc's Sm3Long, 234 slots | 7,720 | 3,508 |

Every 1.x, 2.0 and 3.0 program in `test_intel_hsw_ps20.c` still matches
the interpreter.

Planted bugs, each alone (FAIL lines in the host tests):

| Bug | FAIL lines |
|---|---|
| mad's addend as src1, not src0 | 697 |
| RepCtrl dropped (a push constant read as a whole register) | 430 |
| Claims ignored (an operand takes a register another holds) | 84 |
| Every instruction reads pulled constants in place | 60 |
| Inputs remembered across a flow instruction | 16 |
| A pulled copy over an input keeps the input's record | 16, with ps30_keep_inputs |
| Outside the loop, a hit in any source register | 30, with ps30_keep_inputs |
| In place though a swizzled source reads the destination | 8, with ps30_keep_inputs |
| The pull's zeros kept past a send | 1 |
| No rotation (inputs never kept) | 1: the 512-slot program no longer fits |

Two more changed nothing, and cannot:
- No forgetting at a lookup's start. Outside the loop an operand reads
  only its own register, which texldd writes once, and the send right
  after forgets everything.
- A 1.x modifier written in place in a shared register. 1.x modifiers
  occur only at 1.x, where rotation is off.

`ps30_keep_inputs` was added for the three marked; the first round left
them uncaught.

## The card: run 3, and the clean build

Every card run used a measurement HAL from this tree with the H5e2 run's
three edits (the PS 3.0 list, 4096 textures and stencil 8 in Haswell's
limits, MASKZ in its misc caps), none committed.

| Run | Boot | HAL | SM3 rows |
|---|---|---|---|
| 1 | 457 | H5e2's kernels, the new probes | Temps, the probes' input half pass; DerivVpos, LodDeriv fail |
| 2 | 458 | + vPos into UW | LodDeriv, VposVface (odd pixels too) pass; Long's 512 slots too large |
| 3 | 459 | + the five density changes | all eight pass, Long's 512 slots drawn (887478) |

Run 3 is the card's first three-source mad: every 2.0 and 3.0 row with a
mad passes on it, so the src0 + src1·src2 order holds. Blend9, Bias9,
Sampler9, Size9, Stencil9 and Volume9 fail as at H5e2: claimed for the
measurement, not drawn (H5f).

**Clean build** (boot 460, HAL SHA-256 227D3CB2…, PS 2.0 claimed, this
tree): V9XD9 `Result=PASS` (Ps20, Ps14, Ps13, Depth, Contexts,
Vs20Outputs, Line9, Mip9, Npot9; the Sm3 rows skip). V9XD32 (the release
copy in C:\V9XREL) `Result=PASS`, every verdict line as at H5e2. Point9's
sprite and Clip9's TL-Z sub-lines read FAIL there as before: not claimed.

## Not covered

- Spilling (thirteen or more live temporaries): refused, as before.
- H5f: the caps the PS 3.0 claim needs and their rows.
