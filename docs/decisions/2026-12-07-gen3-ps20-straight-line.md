# Gen3 PS 2.0, step G2: straight-line ps_2_0 lowered, on the host

Date: 2026-12-07. Plan: [`gen3-ps20-pixel-shaders.md`](../plans/gen3-ps20-pixel-shaders.md),
G2. Host only; nothing ran on the netbook.

## What was built

`src\chipsets\intel\i9xx_ps20.c` (`velocity9x\i9xx_ps20.h`) lowers the
shared instruction list (`v9x_sm_parse`) to a Gen3 fragment program
through the existing encoder (`i9xx_fs.c`).

**Registers.**
- r0-r11 are R0-R11; t0-t7 are T0-T7; v0 and v1 are T8 and T9.
- c0-c31 are C0-C31, the shader's def over the application's
  (`v9x_i9xx_ps20_constants`); s0-s15 are S0-S15 as declared.
- R12-R15 are the lowering's own.

**One instruction each**, mostly. These are lowered: mov, add, sub
(a negated add), mad, mul, rcp, rsq, dp3, dp4, min, max, slt, sge, exp,
log, frc, cmp, dp2add, abs (max of x and −x); texld, texldp, texldb;
texkill.

**Where the fragment program is narrower**, the lowering adds a
step:
- One constant register an instruction: a second or third constant is
  moved to R12 or R13 first, as the PS 1.1 lowering does.
- A texture address must be a T or R register, unswizzled and
  un-negated: other addresses go through R14.
- A texture result has no write mask: a masked or saturated one goes
  through R15.
- The rsq and log pages take |x|; the fragment program's RSQ and LOG are
  not documented to. The lowering takes max(x, −x) of the source's x
  into R15 and reads it replicated, since the encoder requires a
  replicated scalar source.
- TEXKILL tests four channels and texkill three: w is set to one in R14
  first. That costs a phase, as any texture instruction from R does.
- A register written in part before any whole write is cleared first,
  through C0's ZERO selectors. The interpreter starts every register at
  zero; the hardware keeps what the last program left.

**Refused** (V9X_STATUS_UNSUPPORTED), for G3: lrp, pow, nrm, crs,
sincos, the m#x# macros, oDepth, ps_1_x programs, and a fog or sampler
remap. Nothing is wired into the HAL yet (G4).

## Host

`tests\host\test_i9xx_ps20.c` parses each shader, lowers it, runs it in
the fragment-program model on eight pixels, and holds oC0 to the shared
interpreter (within 2e-4, relative above 1). Killed pixels must match.
The texture is one function of the coordinates on both sides.

Cases:
- arithmetic with swizzles, negates, masks and _sat, and a three-constant
  mad;
- the scalar and comparing instructions, including rsq and log of
  negatives;
- texld from t and r (a second phase), a swizzled address, a masked
  saturated result, texldp and texldb;
- texkill, and texkill of a register whose w alone is negative;
- a partial first write.

Refused: lrp, oDepth, ps_1_4.

**Watched fail first.** Against a stub that refused every program, all
five lowering cases failed and the three refusals held.

**Mutations, each caught:**
- texkill testing w;
- abs without its negate (rsq read inf);
- sub without its negate;
- the partial-write clear removed.

The last was not caught at first. The model started every R and U
register at zero, so a missing clear read the same answer as the
interpreter. The model now starts them at 12345, standing for what the
hardware's temporaries may hold. The texkill case was also too weak at
first: t0's w was never negative while x, y and z were not, so a lowering
that tested w passed. The `w alone negative` case was added for that.

The PS 1.1 lowering, the encoder's fixed programs and every other Gen3
host test pass under the stricter model.

## Not covered

- The hardware: precision, and whether its RSQ and LOG take |x|. The
  extra max is harmless if they do.
- Everything G3 lists.
