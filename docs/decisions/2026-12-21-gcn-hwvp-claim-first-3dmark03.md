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

## State left on the t630

Boot 50 runs the measurement branch's `ati` package (`4ffa9e08-dirty`).
The desktop is back at 1920x1080x16, and 3DMark03 is closed.
