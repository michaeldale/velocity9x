# TeraScale pixel shaders, step 1: the encoder and a model of the shader core

Date: 2026-12-27

Status: **host only. Nothing here has run on a card.** Step 1 of
[the plan](../plans/ati-terascale-ps11.md). No driver behaviour changes:
nothing in the HAL calls the new functions yet.

## What was added

- `eg_shader.c`: `v9x_eg_alu_encode`, one ALU instruction with every field
  (three sources, negate, absolute, output scale, clamp, bank swizzle), and
  the opcodes `MOV`, `MULADD`, `CNDE`, `CNDGT`, `CNDGE`, `DOT4`, `CUBE` and
  `RECIP_IEEE`. `v9x_eg_cf_alu_constants`, an ALU clause that reads a
  constant buffer. `v9x_eg_tex_sample_unit`, a sample from any unit with any
  coordinate swizzle.
- `tests/host/ts_sim.c`: a model that decodes and runs Evergreen vertex and
  pixel shaders, and refuses what the hardware does not allow.
- `tests/host/test_ts_sim.c`: its tests.

## The words

The new words are held to ones built from Mesa's `eg_sq.h` field macros and
the Evergreen opcode column of its `r600_isa.c`, by a program that includes
no Velocity9x header. The test was run against stubs first and failed 27
checks.

That is one outside source, the same project the encoder's layouts were read
from. The plan also names AMD's instruction set manual and LLVM's R600 test
bytes. Neither is on this machine and neither was fetched, so **that part of
step 1 is open**.

## The model against the card

The model has no interpolator: a vertex carrying the pixel's own values
stands in for it. The shipped shaders were run on four pixels of each of four
V9XEG3D captures from an HD 5450 (M-BXMFA8, October 2026).

| Draw | Capture | Pixels 0, 31, 32, 63 |
|---|---|---|
| `/gouraud` | p2 | all four exact |
| `/modulate` | m1 | 0 and 63 exact; 31 and 32 one step out in one channel |
| `/d3dfog` | p1 | all four exact |
| `/d3dfogtex` | p2 | all four exact |

The two that differ are `295DC035` for the card's `295CC035` and `C7793A12`
for `C7783A12`: blue, half of an odd byte, so a tie at the last step. How the
card rounds a stored colour was not measured, so the test allows one step.

The Direct3D pixel shader is also run in all 32 combinations of op, specular,
fog and colour key against its formula. There is no captured pixel for a
keyed draw here; V9XDDP judged those on the card.

## What the model refuses

Read port conflicts (registers and constants), a scalar slot reading a
register while its constants load, a group with no last slot, slots out of
order, two instructions in one slot, a channel written twice, `DOT4` and
`CUBE` not in all four slots, literals past the clause, a fetch clause off
its 16 bytes or over 16 long, a fetch that depends on its own clause, a
missing barrier, a register read before it is written or past the
allocation, barycentrics overwritten before `INTERP`, a constant outside the
locked lines or its buffer, and a program with no last export. Anything it
does not know, it refuses as well. Most have a test that checks the reason;
the rules are Mesa's `r600_asm.c`.

Twelve faults were put into a copy of the encoder one at a time (wrong
shifts, swapped fog channels, a kill the wrong way round, missing padding and
others). The model's own tests failed for every one.

## Constants, which the plan had only recalled

Mesa confirms the mechanism. A pixel shader constant buffer is
`SQ_ALU_CONST_BUFFER_SIZE_PS_0` (`28140h`, in units of 256 bytes) and
`SQ_ALU_CONST_CACHE_PS_0` (`28940h`, address over 256); both offsets are in
Linux's `evergreend.h`. An ALU clause locks one or two lines of 16 constants
from each of two sets, read as sources 128 to 159 and 160 to 191. A group
reads at most two constant half-registers, so a `MULADD` of three different
constants does not fit in one instruction.

Mesa also sets a fetch resource for each buffer. Whether ALU reads need it is
not known; step 3 will show.

## What only a card can settle

- `CUBE`'s results (x is T, y is S, z twice the major axis, w the face) are
  recalled from AMD's guide, not read from a source here. The face choice is
  the one the GCN model takes from Mesa. Step 6 measures it.
- Whether the hardware agrees with Mesa on any new instruction.
- The model is VLIW5 Evergreen only. Trinity (VLIW4) and R6xx words come with
  steps 9 and 10.

## Gates

On the finished tree: `build-host.ps1`, the stream generator check, and the
rest of `run-checks.ps1` for all nine families passed. `build-host.ps1` first
failed to start its compiler from this worktree: 505 source paths passed
Windows' 32,767-character limit. It now passes them relative to the output
directory. `build-host-msvc.ps1`, which is not in the gate, fails on files
this step does not touch.
