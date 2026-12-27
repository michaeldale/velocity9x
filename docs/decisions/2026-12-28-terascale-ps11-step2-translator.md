# TeraScale pixel shaders, step 2: the translator

Date: 2026-12-28. Plan: [`ati-terascale-ps11.md`](../plans/ati-terascale-ps11.md)
step 2. Host only: **no card has run a translated shader**, and no driver
calls the translator yet.

## What was built

- `src/chipsets/ati/terascale/ts_ps11.c` turns a pixel shader 1.0 or 1.1
  program into a list of ALU groups, texture clauses and one export
  (`include/velocity9x/ts_ps11.h`). The list holds no instruction words.
- `v9x_eg_shader_from_ts` in `eg_shader.c` writes the list as Evergreen words,
  with the inputs' interpolation in front. R6xx's encoder is step 10.
- `tests/host/test_ts_ps11.c` runs the words in step 1's model and compares
  them with the reference interpreter.

It covers every 1.1 instruction and modifier, co-issue, projected, cube and
empty stages, and fog after the shader.

## Result

4,022 programs match the interpreter within 2.0e-4, the GCN test's
tolerance, and kill the same pixels:

- the 21 programs of the shared corpus (`test_vi_ps11.c` now hands each one to
  both translators), 8 pixels each;
- 4,000 random programs of up to 8 arithmetic instructions, 4 pixels each;
- one written to be the longest.

22 pixels of about 16,000 were not compared: a cube or reflection lookup
more than 20 units out, or 0 / 0 from a normal of no length, which
Direct3D leaves undefined.

The largest shader was 844 dwords, 351 slots, 11 clauses and 21 registers.
The plan guessed ten registers, so step 3's most-registers program and the
register and thread limits should be sized for 21.

## Are the tests able to fail?

26 faults were put into the translator and encoder one at a time. The first
run missed three. Two were gaps in the random generator, now closed: it made
no co-issued pair with alpha first, and never read a texture register
nothing had written. The third is not a fault: it drops the padding after a
literal, and the next clause's own padding writes the same zero.

## Found on the way

- **Open Watcom treats a NaN as less than anything here.** `x < 20.0f` and
  `x <= 2.0e-4` were both true for a NaN `x` (`wcl386`, default options). A
  check written `!(difference <= TOLERANCE)`, which looks NaN-proof, passes a
  NaN. This test asks the bits instead. **`test_vi_ps11.c` and
  `test_nv50_ps11.c` still have the weaker form**, so a NaN from the GCN or
  Tesla translator would not be reported. Neither is known to produce one.
- The alpha test is not in the shader. These chips have it in fixed function
  (`SX_ALPHA_TEST_CONTROL`), so the corpus's alpha test cases run here
  without it.

## Choices worth knowing

- Every slot of a group reads the same register in each source position, and
  a group reads one constant at most. No read port can then be asked for
  two registers, so there is no arrangement to search for. The cost is a
  move for an instruction's second constant.
- `texkill` waits until the end and becomes one kill, the last instruction of
  the last clause, as AMD's manual asks. Lookups are made for pixels that
  will die; nothing shows it.
- `texbem` on a cube stage is refused, as the interpreter gives it no
  meaning.

## Not shown

The model could share a misreading with the encoder. Step 3 runs the first
programs on a card. `CUBE`'s signs in particular come from Mesa and are
checked only against our own model until step 6.
