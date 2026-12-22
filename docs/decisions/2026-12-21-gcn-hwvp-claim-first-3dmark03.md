# GCN hardware vertex processing claimed: V9XD9 passes, 3DMark03 does not

Date: 2026-12-21. Machine: HP t630 (W9QI1ED7), Radeon R7E Carrizo
1002:9874, 10.0.1.202. Plan: `docs/plans/ati-gcn-hardware-vertex-processing.md`,
end of step 6.

## What was run

| Build | What it claims | Boot |
|---|---|---|
| main `9738e3c6` (installed as `52630d34-dirty`, the same code: run-checks built the packages before the commit) | GETD3DCAPS9: HWTRANSFORMANDLIGHT, vs_1_1, 96 constants, 16 streams, 8 lights, VertexProcessingCaps 3Ah | 49 |
| branch `gcn-hwvp-psize-measure` `4ffa9e08` (never merged) | the same, plus MaxPointSize 64 and FVFCaps PSIZE; point draws counted, not drawn | 50 |

Evidence: `docs/probe/gcn-hwvp-claim-2026-12-21/`.

## Results

**Release probes and V9XD9, main `9738e3c6`:** the seven release probes
exit 0 with their usual verdicts. V9XD9 gives 158 PASS, 0 FAIL. `/hwvs`
gives HwvsFull, HwvsScale, HwvsCullCcw and HwvsCullCw PASS. V9XD9's full
run makes no hardware-processing device, so `dx9-ff` stayed 0: fixed
function on the GPU was not exercised by it.

**3DMark03, main `9738e3c6`:** the screen was black at two minutes (a test
running full screen). At four minutes 3DMark03 showed "Could not create
vertex shader - Invalid call" over its main window, Score N/A. No score.

**3DMark03, branch `4ffa9e08`:** the same dialog at four minutes. The
driver's counters since the reset (`psize-4ffa9e08-counts.txt`, the last
summary):

| | drawn | no path | program | shape | engine declined |
|---|---|---|---|---|---|
| `dx9-vs` (shader draws) | 291,991 | 0 | 1,087,344 | 2,536 | 9,943 |
| `dx9-ff` (fixed function) | 18,048 | 0 | 0 | 0 | 0 |

Four context summaries were logged before the dialog: game tests ran.

## What the evidence says

- **Game tests ran on the GPU path.** Shader and fixed-function draws were
  drawn through `draw_shader9_vs`. Whether they were drawn correctly was
  not seen: the only frames captured were black or the dialog.
- **Most shader draws were not drawn.** 1,087,344 of 1,391,814 taken shader
  draws (78%) ended in the "program" fate: the function did not parse, there
  was no declaration, or its inputs did not map to the declaration
  (`v9x_vp_vs_inputs`). The counter does not separate the three; that split
  is the next measurement.
- **The dialog is not the point size alone.** 3DMark03.exe holds two vs_1_1
  shaders that write `oPts`, one also `dcl_psize0`, the contrail renderer's
  (`3dmark03-exe-opts-shaders.txt`). With MaxPointSize 1 the runtime cannot
  accept them under hardware processing. But claiming point sizes
  (`4ffa9e08`) left the dialog where it was. **Hypothesis killed:** the
  point size caps as the dialog's cause.
- **Leading hypothesis, not tested:** game test 4. The dialog comes at about
  four minutes, after three tests' worth of contexts, where game test 4
  starts. Game test 4 uses vs_2_0. Under software processing the runtime
  ran it, which is why 3DMark03 completed before the claim (score 473, main
  `67822942`). A hardware device claiming vs_1_1 cannot create a vs_2_0.
  Whether 3DMark03 checks VertexShaderVersion before creating it was not
  checked.

## Consequence

Main's claim, as committed in `9738e3c6`, stops 3DMark03 from completing.
It also leaves most of its shader draws undrawn. Main should not keep the
claim until the "program" failures are understood and fixed, and the
vs_2_0 question is answered: vs_2_0 in the translator, or no claim where an
application needs it.

## Second round (2026-12-22): the causes, one run each

Michael chose to keep the claim on main and fix forward. Each row is one
3DMark03 run on the t630 after a reset into that build; counts are from
V9XD7.LOG (`*-counts.txt` in the evidence folder).

| Build | Change | Shader draws drawn | Not drawn, and why | Outcome |
|---|---|---|---|---|
| main `ce937381` | the "program" fate split | 286,022 | 1,082,187 no declaration; 0 parse; 0 inputs | dialog, ~4 min |
| main `18a5e363` | FVF codes as declarations | 285,953 | 1,077,259 no declaration | dialog, ~4 min |
| main `a5f57e98` | `dx9-vs-why`/`dx9-vs-decl` past the log's allowance | (same) | `dx9-vs-decl`: no slot selected, no FVF, 31 of 32 slots parsed, 165 declarations with no slot | dialog, ~4 min |
| main `f45f7f02` | 256 declaration slots | 603,319 | 0 program/declaration/inputs; 47,229 shape; 16,491 engine | dialog, ~4 min |
| branch `gcn-hwvp-vs20-measure` `abe6b8f0` (never merged) | also vs_2_0 and point sizes claimed | 760,832 | 83,347 no declaration (`dx9-vs-decl`: 255 parsed, 252 with no slot); 19,074 inputs (vs_2_0, which the matcher refuses); 56,000 shape; 25,095 engine | **completes**, score window 2312 |

What this settles:

- **The "program" failures were the declaration table.** 3DMark03 makes
  more vertex declarations than the VP state kept: at least 197 against
  32, and more than 256 by game test 4 (252 with no slot when the run
  was read). Draws under a declaration the state had no slot for were
  dropped. **Hypothesis killed:** SetFVF (`18a5e363` changed nothing;
  the FVF declarations stay, since a shader under SetFVF needs them).
- **The dialog is game test 4's vs_2_0.** Claiming vs_2_0 (and point
  sizes) was the one change, and 3DMark03 ran to its score. Point sizes
  alone did not (`4ffa9e08`, the first round), so vs_2_0 is the cause.
- **2312 is not a score of this driver.** That run left 83,347 draws
  undrawn for want of a declaration slot, 19,074 vs_2_0 draws, and every
  point draw (56,000 shape). Draws not made cost nothing, so the number
  is an upper bound at best. No frame was seen: agent screenshots of a
  full-screen Direct3D test are black (`run-4min.png`).

What main needs before 3DMark03 runs on it under the claim:

1. A declaration table that holds what an application creates: 3DMark03
   needs more than 256.
2. vs_2_0 in the translator (step 4's reference and `vi_vs.c` are 1.1
   only), or game test 4 stops at creation.
3. Point sprites, or the contrails are not drawn (and with point sizes
   not claimed, their shader may not create).
4. A frame seen, for fixed function and shaders both: a windowed run or
   a frame capture.

## Third round (2026-12-22): 1024 declarations, then vs_2_0 on main

| Build | Change | Shader draws drawn | Not drawn, and why | Outcome |
|---|---|---|---|---|
| main `c112f6b6` (package `4e488a34-dirty`, same code) | 1024 declaration slots; deletes counted | 605,154 | 0 program/declaration/inputs; 47,143 shape; 16,769 engine | dialog at game test 4 (VS 1.1 claimed), `decls1024-c112f6b6-3dmark03-dialog.png` |
| main `1253ef5a` (package `c112f6b6-dirty`, same code) | vs_2_0: reference, unroller, translator; VS 2.0 claimed | 788,002 | 0 program, 0 declaration; 8,574 inputs; 61,510 shape; 29,984 engine; 0 failed | **completes**, score window after 11 min, 2029 3DMarks (`vs20-1253ef5a-3dmark03-score.png`) |

What this settles:

- **Declarations are deleted.** `vp-summary` (now with the delete
  count) shows the runtime deleting them: 196, 83, 119 and 5 in the
  `c112f6b6` run's contexts, one left at each end. The 507 held at once
  on the vs20 branch was game test 4's own set; 1024 slots left none
  without a slot in either run.
- **vs_2_0 creates and runs.** Under the VS 2.0 claim no shader failed
  to parse or unroll (0 "program"), and the run reached its score.
  V9XD9 on the same build: 158 PASS / 0 FAIL, `/hwvs` 4 PASS
  (`vs20-1253ef5a-*.TXT`); those GPU tests are vs_1_1, so vs_2_0 is
  checked against the reference only in the host's GCN model.
- **2029 is not yet a score of this driver either.** 100,068 shader
  draws were not drawn (inputs, shape, engine), and no frame was seen.

What is left, from the counts:

1. **Inputs (8,574).** `dx9-vs-why 00000506`: a shader declares
   `dcl_texcoord6` (once `texcoord1`) that the declaration (normal,
   position, one more) does not give. The matcher refuses the draw;
   Direct3D gives such an input a value instead. Which value the
   runtime's software path gives was not checked.
2. **Shape (61,510).** Points and draw ops other than DRAWPRIMITIVE /
   DRAWINDEXEDPRIMITIVE; point sprites are not drawn on this path.
3. **Engine (29,984).** The engine declined; its reasons were not
   split in this run.
4. A frame seen.

## Fourth round (2026-12-22): every shader draw drawn

| Build | Change | Shader draws drawn (VS / FF) | Not drawn | Outcome |
|---|---|---|---|---|
| main `48e11d09` | missing inputs read (0, 0, 0, 1); DrawPrimitiveUP streams; points as two triangles each placed by the VS; lines on the GPU; too-large draws halved; shape and engine split by reason | 589,715 / 16,690 | 0 shape, inputs, declaration, program; engine: only "too large", 436,036 counted (every halved piece, not draws) | score window after 11 min, 962 3DMarks |
| main `df4d37a3` | too-large indexed pieces compacted to the vertices their indices name; a draw still too large counted once | 603,036 / 20,800 | **0 of every kind**, in every summary line of the run | score window after 11 min, 978 3DMarks |

Evidence: `undrawn-48e11d09-*`, `compact-df4d37a3-*`. V9XD9 on
`48e11d09`: 158 PASS / 0 FAIL, `/hwvs` 4 PASS; not run again on
`df4d37a3`, whose change is confined to draws the engine called too
large. The pre-transformed fetch path's own engine declines
(`dx9-fetch-eng`, 78,756) are drawn by the CPU, not lost.

What this settles:

- **The "too large" draws were indexed draws whose indices reach a wide
  vertex span.** Halving them did not help (the span stays); compacting
  each piece's vertices did: none was left.
- **Counts across these rounds are not draw-for-draw comparable**: the
  fates count pieces as offered to the engine, and 3DMark03 draws more
  frames when it runs faster.

What is unmeasured:

1. **No frame has been seen.** Every draw now reaches the GPU, but
   whether each draws the right pixels is unchecked: the vs_2_0
   translation on the card (host model only), point sprites'
   orientation (top-left (0, 0) is assumed), line rasterisation, and
   the (0, 0, 0, 1) default for a missing input.
2. Fixed function's points with POINTSCALEENABLE are refused (counted
   as shape points); none came in this run.

## State left on the t630

Boot 59 runs main `df4d37a3`'s code (package built as
`48e11d09-dirty`, the same sources). The desktop is back at
1920x1080x16, and 3DMark03 is closed.
