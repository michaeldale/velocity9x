# Pixel shader 3.0, slice 5b: flow control, predication, i# and b#

Date: 2026-12-06. Machine: the i5-4570 with the R7 250 (Oland), Windows 98
SE, DirectX 9.0c. Plan: the PS 3.0 step of
[`directx9c-shader-model-3.md`](../plans/directx9c-shader-model-3.md),
slice 5b. Evidence: [`docs/probe/ps30-flow-oland-2026-12-06/`](../probe/ps30-flow-oland-2026-12-06/).
Before it: [`2026-12-06-ps30-straight-line.md`](2026-12-06-ps30-straight-line.md).

## What changed

- **vi_ps20 lowers ps_3_0 flow control** onto GCN's exec mask, by the
  interpreter's rules (`d3d_shader9_ref.c`):
  - `if b#`, `if p0`, `ifc`: the condition into VCC by an ordered f32
    compare, then `s_and_saveexec_b64`. `else` and `endif` restore from
    the saved mask, less the lanes the innermost loop has broken.
  - `rep i#` and `loop aL, i#`: three SGPR pairs (saved exec, broken
    lanes, the counter). The count is held to 0-255 in the table, as the
    interpreter holds it. The loop ends when the count runs out or no
    lane is left.
  - `break`, `breakc`, `breakp`: lanes into the broken mask and out of
    exec.
  - `call`, `callnz`, `label`, `ret`: inlined, at most four deep;
    `callnz` as an if around the body.
  - `setp` writes 1.0 or 0.0 per channel into four VGPRs; a predicated
    instruction computes into scratch and is merged per channel by
    `v_cndmask`.
  - Constant and sampler windows are forgotten at each loop boundary,
    since a later turn may arrive with them reused.
  - The flow SGPRs come off the top of the 96, so a program with flow
    control windows its constants sooner.
- **The constant table** gains i0-i15 (`INTS`, 172) and b0-b15 as floats
  (`BOOLS`, 236): 252 dwords, inside GCN 1's 1020-byte SMRD reach.
  `v9x_vi_ps20_ints` and `v9x_vi_ps20_bools` fill them, defi and defb
  over the application's. **Two new exported symbols**, beside
  `v9x_vi_ps20_constants`, for `d3d_vi.c`.
- **The core keeps SETPIXELSHADERCONSTI and SETPIXELSHADERCONSTB** (DP2
  93 and 94, each entry register, count, then four INT32s or one BOOL
  per register) in the context's PS 9 state, zeroed at context create,
  and hands them to the engine with the float constants. Before, they
  were logged and dropped.
- Still refused: relative addressing (`v#[aL]`), a predicated `texld`,
  and everything slices 5c-5e cover.

## Host

`test_vi_ps20.c` gains, each against the interpreter in gcn_sim:
- nested if/else, with compares on equal operands so GT and GE differ
- rep with breakc against a constant, a counting add after it, a break
  inside an if, an inner rep
- setp, predicated writes, `if p0`, call and callnz
- the application's i# and b# (a count of 4, a negative count, a false
  boolean, defb over the application's)
- fxc's own ps_3_0 for the new V9XD9 row, with b0 true and false, and
  `Sm3Outputs`' ps_3_0, both from `d3d9_probe_sm3.h`
- refusals: `v0[aL]`, predicated texld

50 programs match the interpreter. The flow mutations tried are each
caught, after two survivors made the tests stronger: a breakc mutation
lived until an add followed the breakc in the loop (a break with
nothing after it changes nothing), and GT for GE lived until a compare
on equal operands was added.

## Card

The caps still claim PS 2.0, so the check ran under a measurement HAL
claiming PS 3.0: this tree plus the SWVP measurement's caps, not in the
tree.

V9XD9's new `Sm3Flow` row draws `sm3_flow_hlsl.fx` as fxc compiles it
(`d3d9_probe_sm3.h`). Its ps_3_0 runs `rep i0` with `break_ne` inside
`if_ge`, `if_lt`/`else` on y, and `if b0` around a nested `rep i0`. The
row sets i0 = (8, 0, 1, 0) and b0 = TRUE. Each of eight bands across x
breaks the loop at its own count n. A count the driver dropped (zero)
turns bands 1-7 red; a dropped b0 turns every band yellow.

| Read | Expected | Got |
|---|---|---|
| 8 bands, y = +0.5 (if branch) | FF00FF00 | all FF00FF00 |
| 8 bands, y = -0.5 (else branch) | FF00FF00 | all FF00FF00 |

- The runtime sent SETPIXELSHADERCONSTI (93) as one 24-byte entry and
  SETPIXELSHADERCONSTB (94) as one 12-byte entry (V9XD7.LOG `dx9-op`),
  the layout the spec gives.
- `ps9-summary` rose from 46 to 48 triangles, none refused or dropped.
- Every other row passed under the claim, `Sm3Outputs` included.

## Not covered

- `loop aL` with aL read (relative addressing): slice 5d.
- Dynamic flow control nested deeper than the host programs: the depth
  limit is 32 frames and 48 SGPRs; nothing on the card went past two.
- Divergent loops on the card: the row's loop count varies by band, so
  a quad straddling a band boundary diverges, but no pixel at a boundary
  is read.

## State left

The 4570 runs a HAL built from this tree with no measurement code: PS
2.0 claimed, hash matched. V9XD9 passes there, with `Sm3Outputs` and
`Sm3Flow` skipped.
