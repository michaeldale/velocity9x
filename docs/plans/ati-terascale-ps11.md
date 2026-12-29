# Radeon HD 2000 to HD 7000 (not GCN): pixel shader 1.1 and DDI 8

Date: 2026-12-23. Status: **steps 1 to 8 done, 9 to 11 parked**. Step 1, the
encoder and model ([record](../decisions/2026-12-27-terascale-ps11-step1-model.md)),
has words equal to Mesa's, LLVM's and AMD's manual's. Step 2, the translator
([record](../decisions/2026-12-28-terascale-ps11-step2-translator.md)),
matches the interpreter on the shared corpus and 4,000 random programs.
Step 3 drew seven translated programs right on an HD 5450 on 2026-12-28
([record](../decisions/2026-12-28-terascale-ps11-step3-first-draws.md)).
Step 4 gave the HD 5450 two texture stages the same day
([record](../decisions/2026-12-28-terascale-ps11-step4-two-stages.md)).
Step 5 opened DirectX 8 pixel shaders on the HD 5450, signed bump formats
included ([record](../decisions/2026-12-28-terascale-ps11-step5-ddi8.md)).
Step 6 added cube maps with their levels
([record](../decisions/2026-12-28-terascale-ps11-step6-cubes.md)).
Step 7 added DXT textures
([record](../decisions/2026-12-28-terascale-ps11-step7-dxt.md)).
Step 8 ran 3DMark 2001 SE's Nature and the UT2004 demo, and added 24-bit
depth, which the demo needs at 32 bpp
([record](../decisions/2026-12-28-terascale-ps11-step8-real-programs.md)).
The HD 7570 passed the same checks and 3DMark 2001 SE the same day
([record](../decisions/2026-12-28-terascale-ps11-hd7570.md)).
Parked after step 8 on 2026-12-28, on Michael's word: steps 9 (Trinity), 10 and
11 (R6xx, R7xx) are not started.

These cards have the hardware for pixel shaders and the driver offers none:
DirectX 8 programs see `PixelShaderVersion=0xFFFF0000`. This plan gives them
what the GCN, Haswell and GT218 back ends have: DirectX 8 pixel shaders 1.0
and 1.1, two texture stages, DOT3 and bump mapping, cube maps and DXT.
DirectX 9 (shader 2.0 and 3.0) comes after, in
[a plan of its own](ati-terascale-dx9.md).

The order is Evergreen and Northern Islands (HD 5000 to HD 7000) first, then
Trinity, then R6xx and R7xx (HD 2000 to HD 4000). The method is
[`ati-gcn-ps11.md`](ati-gcn-ps11.md)'s.

## Which chips

| Group | Rows in the driver | ALU | Path |
|---|---|---|---|
| A. Evergreen, Northern Islands | Cedar HD 5450, Redwood HD 5570, Juniper HD 5770, Caicos HD 7470, Turks HD 7570 | VLIW5 | `d3d_eg.c`, `eg_shader.c` |
| B. Trinity | HD 7660D | VLIW4 | `d3d_eg.c`, shaders relocated by `cm_shader.c` |
| C. R6xx, R7xx | RV610, RV630 HD 2600 XT, RS880 HD 4200, RV730 HD 4670 | VLIW5 | `d3d_r6.c`, `r6_shader.c` |

Cayman (HD 6950) is on branch `ati-cayman`, not merged. It would follow
Trinity once it is.

## What carries over

- The parser and program form (`ps11.h`, `d3d_ps11.c`), the reference
  interpreter (`v9x_ps11_run`), and the shader table, constants and
  28-float wide vertex (`d3d_ps.c`).
- The wide clipper, so a guard band is not a precondition. Both back ends
  set `clip_in_core`.
- Fixed-function DOT3 and bump stages as shader programs
  (`v9x_d3d_ps_fixed`).
- The engine hook `draw_shader` and the DDI 8 claim
  (`V9X_DD_ENGINE_CAP_D3D_DDI8`).
- The test corpus: `test_vi_ps11.c` runs 19 programs in a model of the GCN
  shader core against the interpreter.

## What these back ends lack today

Read from the source on 2026-12-23.

| | Today | Needed |
|---|---|---|
| ALU encoder | two-operand ops, literals, a clamp, negate and abs on some sources, kill | three-operand ops (`MULADD`, `CNDGT`/`CNDGE`), `DOT4`, `CUBE`, `RECIP_IEEE`, output scale, constants |
| Shader size | 128 dwords at most; the seven fixed shaders have 256 bytes each | larger; see below |
| Texture units | 1 | 2 for fixed function, 4 for shaders |
| Vertex shader outputs | colour, specular, one coordinate | colour, specular, four coordinates |
| Texture formats | 565, 1555, 4444, 8888, X888 | V8U8, Q8W8V8U8, L6V5U5, X8L8V8U8, DXT1 to DXT5 |
| Texture layout | linear | cubes and block-compressed surfaces, probably 1D tiled |

**Shader size.** On Evergreen the pixel shader interpolates its own inputs,
four ALU slots for each pair of channels. Six four-channel inputs are 48
slots, or 96 dwords, before any arithmetic. R6xx and R7xx are not built that
way: `r6_shader.c` receives its inputs already in registers.

## Design choices

1. **One lowering, two encoders.** `ts_ps11.c` turns the shared program into
   a list of ALU groups, texture clauses and an export, with no bit layouts
   in it. `eg_shader.c` and `r6_shader.c` each encode the list. A fix to
   the arithmetic then reaches every chip.
2. **Simple scheduling.** Each group reads only registers that an earlier
   group wrote, never the previous group's forwarded result. That is what
   the shipped fog and colour-key code does, and it was measured. An
   instruction whose swizzled sources could collide on a register read port
   is split into one channel per group. Shaders come out longer than AMD's
   compiler would make them; 1.1 allows eight arithmetic instructions.
3. **No fifth slot.** Only the four vector slots are used, so the same group
   is legal on VLIW5 and VLIW4. The exception is `RECIP_IEEE`, which Mesa's
   table gives to the scalar slot on R6xx to Evergreen; Cayman needs its own
   form. It is needed for projected coordinates and cubes only.
4. **Constants from a buffer.** Constants and bump matrices are read from a
   constant buffer in the vertex arena, so a shader is built once per
   program and not once per constant change. R6xx may use its constant
   registers instead. Both mechanisms are recalled, not checked: step 1
   confirms them against Mesa and Linux before anything depends on them.
5. **A shader cache.** Built shaders are kept in VRAM by serial number and
   variant (stages that are cubes, projected or empty, fog, alpha test), as
   the other back ends keep theirs. Today's per-draw shader is written again
   for every batch.

## Steps

Each step ends with its gate. Every chip of group A offers DDI 8 since step 8:
they share one shader core and one engine, and the HD 5450 passed. The plan
first held each chip back until it had passed itself; that went against the
project's rule that a fix goes to every chip of the same design (Michael,
2026-12-28). A chip that misbehaves is taken out on its own.

### Group A

**1. The encoder and a model of the shader core (host only).** Add the
missing instructions to `eg_shader.c`. Write `ts_sim.c`, which executes the
emitted words: clauses, groups, literals, write masks, scale, clamp and
kill. It also **rejects** what the hardware does not allow: port conflicts,
a missing end-of-group bit, a clause that is too long or misaligned. Pin the
new words to a source other than ourselves: Mesa's field definitions and
`r600_asm.c`, AMD's instruction set manual and LLVM's R600 definitions.
*Gate:* `build-host.ps1`; the shaders already shipped run in the model and
give the colours they give on the cards.

**2. The translator (host only).** `ts_ps11.c` for all of 1.1: arithmetic
with every modifier, `lrp`, `cnd`, `dp3`, co-issue, `tex`, `texcoord`,
`texkill`, `texbem`, `texbeml` and the `texm3x3` family.
*Gate:* every program in the shared corpus matches `v9x_ps11_run` in the
model, within the tolerance the GCN test uses.

**3. The first shader on a card, outside the HAL.** Extend V9XEG3D with
`/ps11:0-5`: the six programs V9XSICP ran on the Oland.
*Gate:* every judged pixel in tolerance at 32 and 16 bpp, the CP idle
afterwards. A failure here costs a probe run, not a broken desktop.
Passed on the HD 5450 on 2026-12-28, with a seventh program of 21
registers.

**4. Two texture stages for fixed function.** A second texture resource and
sampler, a vertex shader with the second coordinate, `texture_stages = 2`.
*Gate:* V9XD32 T12 and T13 pass at both depths; no other V9XD32 verdict
and no V9XDDP key changes.
Passed on the HD 5450 on 2026-12-28. The combines are 1.1 programs through
step 2's translator, in the cache step 5 uses.

**5. `draw_shader` and DDI 8.** The wide vertex layout, the vertex shader
with six outputs, four texture units, the shader cache, fog and alpha test
after the shader, and the claim in `cedar_hw16.c`.
*Gate:* V9XD32 T19 runs, all rows right except those waiting for step 6;
V9XD32 `/ddi6` unchanged; 3DMark 2001 SE completes with no draw refused.
Also run dispbench's `Draw.IndexRange.NegativeBase`. It draws nothing on the
HD 7570, and every chip that offers a shader version passes it
([issue](../issues/2026-12-23-dx8-negative-base-vertex-draws-nothing.md)).
That DDI 8 will fix it is a guess.
Passed on the HD 5450 and the HD 7570 on 2026-12-28, NegativeBase included.

**6. Cube maps.** Placement of a whole cube, the `CUBE` instruction and its
reciprocal. The signed formats were moved to step 5, because the core
publishes them with the shader version; T19 Normal and Bem passed there.
*Gate:* T19 Cube has no bad pixel at both depths.
Passed on the HD 5450 on 2026-12-28, with a new row, CubeMips, that reads
four levels of all six faces.

**7. DXT.** The layout is measured by probe first: on GCN a linear
compressed texture did not sample by the documented rule and 1D tiles did.
*Gate:* T19 Dxt1 and Dxt3 pass; DXT mip chains, including non-square ones.
Passed on the HD 5450 on 2026-12-28, DXT5 and DXT cubes included. 1D tiles
again, but with another order of blocks inside a tile than GCN's.

**8. Real programs.** 3DMark 2001 SE's Nature, with frame grabs, and one
DirectX 8 game. The score is recorded, not compared.
*Gate:* the frames are right by eye and the engine was never given up.
Passed on the HD 5450 on 2026-12-28 with Nature and the UT2004 demo.

### Group B: Trinity

**9.** `v9x_cm_shader_from_eg` relocates whole Evergreen shaders already.
Extend it for constant buffers, longer clauses and the reciprocal, run the
corpus through the model in VLIW4 mode, then steps 3 to 8's gates on the
card. Trinity shares `d3d_eg.c`, so until this step its row must keep one
texture stage and no DDI 8.

### Group C: R6xx and R7xx

**10.** The second encoder, in `r6_shader.c`, including the R7xx rewrite
(`v9x_r6_shader_to_r7xx`), which today knows two-operand instructions only.
The translator and corpus are step 2's.

**11.** Steps 3 to 8 on R6xx and RS880. The RV730 comes last: its CP stalls
when draws are queued, and the driver drains after each one
([issue](../issues/2026-12-16-rv730-3dmark2001se-machine-hang.md)). Shaders
do not fix that and will not hide it.

## Machines

Looked up on the relay on 2026-12-23. "Offline" gives the last contact.

| Chip | Machine | State |
|---|---|---|
| Turks HD 7570 | M-P2BQPT | **online**, remote help on |
| Cedar HD 5450 | W9QI0DAD, Michael's | in that machine on 2026-11-26; its last known address did not answer |
| Juniper HD 5770 | M-BXMFA8 | offline since 2026-12-12; card last confirmed 2026-11-26 |
| Trinity HD 7660D | M-D7TFW4 | offline since 2026-11-28 |
| RS880 HD 4200 | M-08VNTK | offline since 2026-12-10 |
| RV730 HD 4670 | M-0Q9BFK | offline since 2026-12-17, remote help paused |
| RV630 HD 2600 XT | none | the card left M-NZHWBR |
| Caicos, Redwood, RV610 | none reachable | Redwood's tester is on GitHub issue 16 |

Steps 1 and 2 need no machine. For steps 3 to 7 the HD 5450 is preferred,
because a hang on it does not need somebody else to press a button. If it is
not available, the HD 7570 is the first chip instead of the second.

A chip nobody can run gets the claim with its siblings, and its record says
that it was not run.

## Risks

- **A bad shader can hang the machine.** On Trinity, one shader cut short
  before its export never finished. The model's checks and step 3's
  probe exist for this.
- **The model can share our misreading.** Step 1 therefore pins words to
  outside sources, and step 3 decides.
- **16-bit code space.** The `ati` driver's `_TEXT` went 3 bytes over its
  budget on 2026-12-22. The claim should fold into the constant that already
  stamps Direct3D; check the size in step 5 before writing more there.
- **Register and thread limits.** The configuration tables were taken for
  shaders using three or four registers. Shader 1.1 needs up to 21 as step 2
  translates it. Step 3 must include a program that uses the most registers.
- **CPU cost.** The core transforms nothing here, but a wide vertex is 112
  bytes. That is the same cost the other back ends had at this stage.
- **HD 5000 to HD 7000 regressions.** These rows work today. Steps 4 and 5
  change the common draw path, so each needs the unchanged-verdict check on
  at least one card.

## Left out

- Hardware vertex processing. DirectX 8 vertex shaders run on the CPU, as
  they did first on GCN.
- DirectX 9. The same lowering is meant to carry 2.0 later, which is one
  reason for choice 1.
- Shaders 1.2 to 1.4: the shared parser refuses them on every chip.
- 24-bit depth and stencil, 2D tiling, a measured guard band, and speed work.

## Size

Not estimated in days. By comparison, the GCN back end's 1.1 translator is
1,082 lines, its model 1,365 and its test 846; the GT218's translator is 727.
Group A's steps 1 and 2 are about that much again. Group C adds an encoder
and a texture path but no translator.
