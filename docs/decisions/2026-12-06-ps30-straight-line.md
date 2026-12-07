# Pixel shader 3.0, slice 5a: straight-line programs, inputs by semantic

Date: 2026-12-06. Machine: the i5-4570 with the R7 250 (Oland), Windows 98
SE, DirectX 9.0c. Plan: the PS 3.0 step of
[`directx9c-shader-model-3.md`](../plans/directx9c-shader-model-3.md),
slice 5a. Evidence: [`docs/probe/ps30-straight-line-oland-2026-12-06/`](../probe/ps30-straight-line-oland-2026-12-06/).
Background: [`2026-12-06-sm3-swvp-measurement.md`](2026-12-06-sm3-swvp-measurement.md).

## What changed

- **vi_ps20 takes ps_3_0** programs within 2.0's instructions and
  registers: r0-r11, c0-c31, texld, oC0, oDepth.
- **Inputs are matched by semantic.** A ps_3_0 declares each input
  v0-v9 with a semantic, and the lowering reads it from the parameter
  that semantic names: COLORk from parameter k, TEXCOORDk from 2 + k.
  Those are the slots the wide vertex and the wide9 VS already carry.
- **Refused in this slice**, so not mistranslated:
  - other semantics
  - flow control and predication
  - vPos and vFace
  - the 3.0-only instructions
  - r12 and up, c32 and up
- **The core fills the wide vertex by semantic for a ps_3_0.**
  Coordinate set k goes to slot k, whatever the stages' TEXCOORDINDEX
  says, since 3.0 has no texture stages for inputs.

## Host

`test_vi_ps20.c` gains:
- inputs out of semantic order in the registers (v0 TEXCOORD3, v1
  COLOR1, v2 TEXCOORD0, v5 COLOR0)
- a lookup through v3, cmp and oDepth from an input
- a def into oC0
- four refusals: NORMAL, r12, c32, if

The harness feeds the interpreter, which reads 3.0 inputs by register,
from each dcl's semantic. 43 programs match the interpreter. Each of
these mutations is caught: the COLOR or TEXCOORD index map, reading
inputs by register number, and dropping the parameter from the
interpolation set.

## Card

The caps still claim PS 2.0, so the check ran under a measurement HAL
that claimed PS 3.0. That HAL was built from this tree plus the caps
from the SWVP measurement, and is not in the tree.

V9XD9's `Sm3Outputs` row draws `sm3_vs_outputs.fx`'s pair through it.
The vs_3_0 writes TEXCOORD0-7 and COLOR0-1 with values a colour could
not carry; the ps_3_0, as today's fxc compiles it, checks each in
straight-line cmp code (c0-c12, r0-r1) and draws green, or red naming
the first wrong input.

| Row | Expected | Read |
|---|---|---|
| Sm3Outputs | FF00FF00 | FF00FF00 |

The device's `ps9-summary` rose from 44 to 46 triangles (the row's
two), none refused or dropped. Every other row passed under the claim:
Draw, Scissor, Ps20, Ps14, Ps13, Depth, Contexts and Vs20Outputs. So,
on the card:
- the runtime's FLOAT4 declaration is laid out by the core
- the wide9 VS interpolates every slot
- the ps_3_0 reads each input from the parameter its semantic names

## Not covered

- Flow control, vPos/vFace, texldl/texldd/dsx/dsy, c32-c223 and r12-r31:
  slices 5b-5e.
- Fog under a ps_3_0. The core still applies its fog after the shader
  when the state asks for it. Whether DirectX 9 applies fixed-function
  fog after a ps_3_0 was not checked.
- A ps_2_0 reading a float colour above 1: no case reaches the driver by
  the evidence so far.

## State left

The 4570 runs a HAL built from this tree with no measurement code: PS
2.0 claimed, hash matched. V9XD9 passes there, with `Sm3Outputs`
skipped.
