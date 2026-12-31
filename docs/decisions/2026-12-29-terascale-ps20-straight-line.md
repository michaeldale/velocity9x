# Pixel shader 2.0 for the HD 5450: straight-line programs, on the host

Date: 2026-12-29. Step 2 of
[`ati-terascale-dx9.md`](../plans/ati-terascale-dx9.md). **Nothing here has run
on a card, and the driver does not use it yet.**

## Decision

`ts_ps20.c` turns a parsed ps_2_0 program into the same list of groups and
clauses the 1.1 translator makes, and the same encoder writes it. It takes all
of 2.0's arithmetic, `texld` on 2D samplers, c0-c31, t0-t7, v0, v1 and oC0,
with fog after the shader. It refuses `texldp`, `texldb`, cube and volume
samplers, `texkill`, oDepth, oC1-oC3 and every other version: steps 3 and 5.

It is a file of its own, not a branch in `ts_ps11.c`. The two repeat some small
helpers, but the operands, inputs and constant table differ, and the 1.1 path
is the one that has run on cards.

## Choices

- **Constants.** A clause locks c0-c31 whole (two lines of 16). The fog colour
  is in a third line, so the fog's groups start a clause of their own.
- **A group still reads one constant.** A second or third goes through a move
  first. The hardware allows more, by rules the model does not check.
- **Zero times anything is zero** (`MUL` and `MULADD`, not the IEEE forms), as
  Direct3D 9 programs expect. The interpreter is IEEE, and differs only where
  it gives a NaN.
- **`log` and `nrm` use the clamped scalar forms**, so the logarithm of 0 is
  -FLT_MAX and a zero vector's factor is FLT_MAX, as Direct3D says.
- **`sincos`** divides by 2 pi and brings the turn within -1/2 and 1/2 first.
- **The list grew:** 1024 slots, 32 lookups, 80 clauses, 11 inputs. The most a
  ps_2_0 program can need is about 960 slots.

## Sources

The opcodes for FRACT, EXP, LOG, RECIPSQRT, SIN and COS, and SIN and COS
taking turns, are from LLVM 17 (`R600Instructions.td`,
`EvergreenInstructions.td`, `LowerTrig` in `R600ISelLowering.cpp`), and AMD's
Evergreen instruction set manual (2010) gives the same numbers. The manual says
that LOG_CLAMPED turns minus infinity into -MAX_FLOAT and RECIPSQRT_CLAMPED
turns infinity into MAX_FLOAT, which is what the model does. It lets SIN and
COS take up to 256 turns; the reduction to one is kept, as LLVM does it.

## Checked

Host tests, in the shader-core model against the reference interpreter:

- 16 programs of the shared 2.0 corpus, two quads each, and 1,500 random ones.
  The corpus programs step 2 does not take are refused, each for a reason the
  test works out for itself.
- The longest ps_2_0 program that the test could build: 32 lookups, each of the
  last one's result, and 64 arithmetic instructions. 770 slots, 65 clauses,
  1,836 dwords.
- 18 faults put in on purpose, one at a time. The tests first caught 15. An
  empty sampler's alpha, a register read before it was written and `dp2add`'s
  third source had nothing testing them. With a program for each, all 18 fail.

The full nine-family gate passes. `ts_ps20.c` is not in the driver build until
step 4.

## Open

- 1,836 dwords is 7.2 KB; a program slot on the card is 4 KB (step 4).
- Every new instruction, on a card (step 4).
