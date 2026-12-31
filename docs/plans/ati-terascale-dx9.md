# Radeon HD 5000 to HD 7000 (not GCN): DirectX 9, pixel shaders 2.0 and 3.0

Date: 2026-12-29. Status: step 1 done on the HD 5450
([record](../decisions/2026-12-29-terascale-ddi9-hd5450.md)); step 2 done on the
host ([record](../decisions/2026-12-29-terascale-ps20-straight-line.md)); step 3
done on the host
([2.0](../decisions/2026-12-29-terascale-ps20-lookups-kill-depth.md),
[1.1 to 1.4](../decisions/2026-12-29-terascale-ps1x-in-dx9.md)); step 4 done on
the HD 5450 ([record](../decisions/2026-12-29-terascale-ps20-draws-hd5450.md));
step 5 done on the HD 5450
([record](../decisions/2026-12-29-terascale-ps30.md)); step 6 part done:
3DMark03 and AquaMark 3 complete on the HD 5450
([record](../decisions/2026-12-29-hd5450-3dmark03-aquamark3.md)), no game has run.

Follows [`ati-terascale-ps11.md`](ati-terascale-ps11.md), whose translator
list, encoder, shader-core model and draw path this extends, and
[`directx9c-shader-model-3.md`](directx9c-shader-model-3.md), the parent plan.
The order is the one Gen3 and Haswell used
([`gen3-ps20-pixel-shaders.md`](gen3-ps20-pixel-shaders.md),
[`haswell-ps20-ps30-pixel-shaders.md`](haswell-ps20-ps30-pixel-shaders.md)):
the driver interface first, then the lowering on the host, then the draw.

## Goal

DirectX 9 programs get DDI 9 and pixel shaders 2.0, then 3.0, on the VLIW5
cards: HD 5450, 5570, 5770, 6450, 7350, 7470 and 7570. The HD 5450 in W9QI0DAD
is the test card. Vertices stay on the CPU here; moving them to
the card is [a plan of its own](ati-terascale-vertex.md). DirectX 8 programs stay at DDI 8.

Not here: Trinity and R6xx/R7xx, which are parked in the 1.1 plan (Michael,
2026-12-28), and hardware vertex processing.

## What exists

- **The shared core:** the DDI 9 handshake, `v9x_sm_parse` for ps_1_x to
  ps_3_0, the shader and constant tables, the wide vertex
  (`V9X_R3D_SHADER9`), and the D3DCAPS9 builder.
- **Three lowerings of the same instruction list:** `vi_ps20.c` (GCN),
  `hsw_ps20.c` and `i9xx_ps20.c`, with a test corpus.
- **On these cards:** `ts_ps11.c` (1.1 to a list of ALU groups and clauses),
  `eg_shader.c` (the encoder), `ts_sim.c` (the model, which also rejects what
  the hardware does not allow), a cache of 128 programs of 4 KB, and constants
  read from a buffer in the vertex arena.

## The fit

The right-hand facts about the hardware are **recalled** unless marked. Each
is checked against AMD's manual, Mesa or LLVM in the step that needs it.

| | ps_2_0 / ps_3_0 | Evergreen | Consequence |
|---|---|---|---|
| Arithmetic | 64 / 512 slots | clauses of 128 slots | Size is bounded by our 4 KB program slot, which must grow (step 4), and the list's 1024 slots, enough for 2.0 (step 5 for 3.0) |
| Temporaries | r0-r11 / r0-r31 | about 120 registers a thread | They fit. The register split between shader stages is set for few registers; a program of 21 has run (measured, 1.1 plan step 3) |
| Constants | c0-c31 / c0-c223 | constant buffer, locked in lines of 16 | A clause locks two lines, so a program reading widely needs more clauses |
| rcp, rsq, exp, log, sin, cos | | the fifth (scalar) slot | New instructions; reciprocal exists |
| Samplers | s0-s15 | at least 16 | One to one; four are programmed today |
| texldp, texldb, texldl, texldd | | sample with bias, with level, with gradients | texldp divides first |
| Flow control (3.0) | if, loop, rep, break, call, predication | clause-level jump, else, pop, loop and break with a stack | Structured flow maps directly; the model gains the stack |
| vPos, vFace | | loaded into a register on request | Step 5 |

## Steps

Host first where it can be, then the HD 5450. A decision record and a commit
a step.

- **1. DDI 9, shaders unchanged.** Set `ddi9` on the Evergreen table and place
  DirectX 9's lightweight mip chains, which arrive as their top surface alone.
  *Gate:* V9XD9 at DDI 9 with PS 1.1: Draw, Scissor, Mip9 and Npot9 pass, rows
  not claimed say so; V9XD32 unchanged.
- **2. Straight-line 2.0, host.** `ts_ps20.c`: arithmetic, `texld` on 2D, the
  constant table, t0-t7, v0, v1, oC0. *Gate:* the shared corpus matches the
  interpreter in the model.
- **3. The rest of 2.0 and 1.x, host.** `texldp`, `texldb`, cubes, `texkill`,
  oDepth, the expansions, and 1.2 to 1.4, which DDI 9 sends down this path.
- **4. `draw_shader9` and the PS 2.0 claim.** A vertex shader that exports
  eight coordinate sets and two colours, sixteen samplers, larger program
  slots. *Gate:* V9XD9's Ps20, Ps14, Ps13, Contexts, Vs20Outputs and Depth
  rows pass; V9XD32 unchanged.
- **5. PS 3.0**, in slices as on Haswell: semantics, flow control and
  predication, vPos and vFace, gradients and explicit levels, 224 constants
  and 32 temporaries, then the caps 3.0 requires (blend operations, bias,
  samplers, sizes, stencil, volumes, points), then the claim.
- **6. A real program.** 3DMark03 and one DirectX 9 game, frames checked by
  eye. The score is recorded, not compared.

## Risks

- **DirectX 9 programs that run at DDI 8 today move to DDI 9 at step 1.** A
  fault there is a regression, so step 1's gate runs before anything is built
  on it.
- **A bad shader can stop the machine.** The model's checks come first, and
  new instructions run in V9XEG3D before the driver uses them.
- **The other cards.** Every card of this design gets each step (Michael,
  2026-12-28). Records name which cards have run it.
- **DXT lightweight chains** sample their top level only, as on GCN: the
  levels are tiles, which the core's row copy cannot fill. Whether the runtime
  makes any is not known.
