# Pixel shader 2.0 for the HD 5450: lookups, texkill and depth, on the host

Date: 2026-12-29. The 2.0 half of step 3 of
[`ati-terascale-dx9.md`](../plans/ati-terascale-dx9.md); follows
[the straight-line record](2026-12-29-terascale-ps20-straight-line.md).
**Nothing here has run on a card, and the driver does not use it yet.**

## Decision

`ts_ps20.c` now takes all of ps_2_0 but oC1-oC3: `texldp`, `texldb`, cube and
volume samplers, `texkill` and oDepth. Shaders 1.2 to 1.4 are the other half of
step 3 and are still refused.

- **texldp** multiplies the coordinates by the reciprocal of w first.
- **Cubes** use the CUBE instruction as the 1.1 path does. A bias goes in the
  channel that held the major axis, which nothing reads by then.
- **texkill** keeps the least x, y and z of every register it is given, as each
  is at that point. One kill in the last group tests it.
- **oDepth** is exported to the computed-Z target before the colour, x alone.

## Where the bias comes from

The sources disagree on `SAMPLE_LB`:

- AMD's manual (2010, page 9-275) says it adds a constant from the
  instruction's LOD_BIAS field.
- Mesa's r600 driver uses it for a bias that differs per pixel, taken from the
  source's w (`sfn_instr_tex.cpp`: "lod or bias go into w").

The code follows Mesa, whose version is the one `texldb` needs. **The host
model takes the same reading, so it cannot tell which is right.** Step 4 must
draw a `texldb` whose bias shows before PS 2.0 is claimed.

## Checked

Host tests, in the shader-core model against the reference interpreter:

- 25 programs of the shared 2.0 corpus, two quads each, now with its lookup,
  cube, volume, texkill and depth programs.
- 1,500 random programs over 2D, cube and volume samplers with all three
  lookup forms and texkill. About one in eight is not compared, because a
  `texldp` by a w near zero leaves the range the test compares.
- 13 faults put in on purpose. The tests caught 11. One changed nothing the
  program computes. The other, `texkill` of a register that was only part
  written, had no test; it has one now and fails.

The full nine-family gate passes.

## Open, for step 4

- `SAMPLE_LB`'s bias, on the card.
- The depth export needs the draw to turn on `Z_EXPORT_ENABLE` and to stop
  testing depth early. Nothing sets either yet.
- Volume textures cannot be bound yet (step 5).
