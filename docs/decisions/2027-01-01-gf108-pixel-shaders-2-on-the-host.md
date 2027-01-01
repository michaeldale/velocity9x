# GeForce GT 630 (GF108): pixel shaders 2.0 in 63 registers, on the host

Date: 2027-01-01. No card: M-WR8B90 is offline. Slice 1 of
[the plan](../plans/nvidia-gf108-directx9.md); its gate is met. **Nothing here has run on
the chip, and the driver does not offer it yet.**

## Result

| | RTX 3080 | GT 630 |
|---|---|---|
| Programs of 2.0 and 1.x from the shared tests | 3,359 | 3,359, none refused |
| Agree with the reference interpreter | all | all, in the model of the instructions |
| Most registers any of them needs | not counted apart from 3.0 | 32 of 63 |
| Twelve temporaries alive, ten inputs, a depth | | 60 |
| Longest 2.0 program | 10,860 words | 3,646 words, of another program |

3.0 is refused, as planned.

## How

`gf108_vs.c` already wrote down what the RTX 3080's translator asks for and gave out
registers afterwards, for vertex programs. It does so for pixel programs now, with four
additions:

- **An input is fetched where it is read**, its division by w with it, and may give its
  register up and be fetched again. Ten inputs at once would be 40 registers.
- **Fetches** get their coordinates and result side by side; values in the way are moved.
- **The colour** goes to R0 to R3 at the end, where it is not there already.
- **Encoded twice**, so that a program asks for no more registers than it uses. That
  fewer registers make the chip faster is expected, not measured.

The vertex programs, which have run on the card, are word for word what they were. So is
the RTX 3080's compiled code.

## Passing proved little at first

The shared programs never run short of 61 registers, and nine of the first fifteen faults
put in on purpose went unseen. Two tests were added:

- `gf108_tight.c`: the same code with 11 registers to give out. 2,688 of the 3,359
  programs still fit and all of those are right.
- 4,000 random programs of three temporaries that change places. At full size all fit; of
  the cramped ones 2,566. All are right.

Of 17 faults 14 are caught now. The other three change no result: one only picks a worse
register to give up, and two need something the translator never asks for.

## A fault found on the way: the depth of a 1.x shader

`texm3x2depth` and `texdepth` left the depth in R5, where the RTX 3080 looks for it. This
chip looks in R4: Mesa's `nvc0_program.c` leaves a register out only from Kepler on (read
in Android's copy). The GT 630's Direct3D of 2026-12-31 has it wrong. Fixed, and the model
looks in R4 too. No test that ran on the card writes a depth, so neither the fault nor the
fix has been seen there.

## Not shown

- The chip. New there: textures past the eighth by number, kills after fetches, and
  programs of this length. Which forms of a fetch it has run already, of a volume, a cube
  or with a bias, was not looked up.
- The draws that would use these programs: slice 2.
