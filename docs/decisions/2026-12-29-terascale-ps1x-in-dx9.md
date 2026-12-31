# Pixel shaders 1.1 to 1.4 under DirectX 9 for the HD 5450, on the host

Date: 2026-12-29. The other half of step 3 of
[`ati-terascale-dx9.md`](../plans/ati-terascale-dx9.md); follows
[the lookups record](2026-12-29-terascale-ps20-lookups-kill-depth.md).
**Nothing here has run on a card, and the driver does not use it yet.**

## Decision

`ts_ps20.c` takes ps_1_1 to ps_1_4 as well as ps_2_0. DirectX 9 hands both over
in the same tokens, and `v9x_sm_parse` reads both. 1.1 is among them because a
DirectX 9 program's 1.1 shaders come this way too. `ts_ps11.c` stays as it is
for DirectX 8.

- **Range.** Every arithmetic result is shifted, then saturated or held to
  PixelShader1xMaxValue, in the interpreter's order. An instruction that is not
  plainly saturated costs two extra groups. The hardware has an output scale
  that could save one for some shifts; it is not used.
- **Source modifiers** (`_bias`, `_bx2`, `1-`, `_x2` and their negatives) are
  worked out in a temporary first, a group each.
- **Co-issued pairs** read everything before either writes.
- **Stage state.** The bump matrices and luminances go in the constant table
  after c7, where a 1.x shader cannot reach, so they are locked with its
  constants. Which stages are cubes or projected is part of the program.
- **Zero.** `texdepth`, `texm3x2depth`, `_dz` and `_dw` give 1 when they divide
  by 0, as Direct3D says.
- **Refused:** ps_1_0, a stage of the wrong kind for its instruction, and a
  `texm3x` form without exactly its rows.

## Checked

Host tests, in the shader-core model against the reference interpreter:

- The shared corpus's 1.1 to 1.4 programs, two quads each, and the 1.1 programs
  the fixed-function stages make.
- 2,000 random programs of 1.1 to 1.4, 1,951 of them compared. The others
  divide by something near zero and leave the range compared.
- 30 faults put in on purpose, one at a time. The tests caught all 30.

The full nine-family gate passes.

## Open

- Everything here on a card (step 4).
- What the two extra groups cost a 1.4 program on the HD 5450 is not measured.
