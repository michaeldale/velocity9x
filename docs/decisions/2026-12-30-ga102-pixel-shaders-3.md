# RTX 3080: pixel shaders 3.0

Date: 2026-12-30. Machine: M-Y594FB (remote help), GeForce RTX 3080
`10DE:2216`, Windows 98 SE, `nvidia` package. Boot 92, build `ga102-ps30-1`.
Slice 6 of [nvidia-ga102-dx8-dx9.md](../plans/nvidia-ga102-dx8-dx9.md).

## Decided: pixels stay together

Mesa's compilers let the pixels of a group part at a branch and bring them
together with the chip's barriers. We do not. All 32 run every instruction,
and one that is not in a branch only has its writes held back by a predicate.
The chip jumps only over what no pixel of the group is in, which its vote
instruction tells.

- A texture lookup, or a derivative, always finds its whole quad, as in the
  reference interpreter.
- The schedule of delays and barriers stays one straight line: everything
  pending is waited for before a branch and before a label.
- The cost is that a group whose pixels disagree runs both sides. A short
  branch is run whole rather than jumped over.

Which pixels are in is one number each: how many branches and loops must end
before the pixel is in again. It serves any depth of nesting with one register.

## What changed

- `ga102_ps20.c` takes `ps_3_0`: inputs by their semantic, 32 temporaries, 224
  constants, i# and b#, if, rep, loop, break, call, predicates, `v#[aL]`,
  `vPos`, `vFace`, `dsx`, `dsy`, `texldl` and `texldd`. Refused: a second colour
  target, `texldd` on a cube or a volume, a predicated `texkill`, and a program
  over 32,768 words.
- The chip has no index into registers, so `v#[aL]` tries each input in turn.
- Six instructions in the encoder: shfl, fswzadd, vote, txd, nop, bra.
- A draw sends only as many constants as its shader reads.
- The front face is always set clockwise. Before, it was set only with a
  two-sided stencil, and `vFace` needs it.

## On the host

4,737 programs agree with the reference interpreter in colour, depth, kills and
lookups, 1,306 random 3.0 ones among them; 1,380 of the 4,737 were refused
before. The model runs a quad at a time and stops where its pixels would part.
Twelve faults put in on purpose were each caught.

Each of the 24 kinds of instruction, 2,000 random ones each, is the same bits as
Mesa's two encoders give, but for the field named in
[slice 5's record](2026-12-29-ga102-directx9.md).

The longest program of 512 slots tried is 25,000 words. 507 `cmp_sat` of negated
and swizzled constants do not fit and are refused; no shader is known to be like
that.

## Measured on the card

V9XD9 ([report](../probe/ga102-ps30-2026-12-30/boot92-V9XD9.txt)) passes on its
first run with 3.0 claimed:

| Row | What it shows |
|---|---|
| Sm3Outputs | ten inputs by semantic |
| Sm3Flow | a loop each band of pixels leaves at its own count, if and else, i0, b0 |
| Sm3VposVface | the pixel's whole-number position, and front as clockwise |
| Sm3LodDeriv | dsx, dsy, v0[aL], texldl, texldd |
| Sm3Constants, Sm3Temps | c0 to c223, r11 to r31 |
| Sm3Long | 234 slots, and 512 |
| Sm3Limits | 24 nested ifs both ways, four nested loops |

V9XD32 passes as before
([report](../probe/ga102-ps30-2026-12-30/boot92-V9XD32.txt)).

**Claiming 3.0 changed nothing seen in what ran before:**

- 3DMark 2001 SE 8,627; 8,601 on the build before
  ([score](../probe/ga102-ps30-2026-12-30/boot92-3dmark2001-score.png)).
- Half-Life 2's opening 28 and then 20 frames a second at 1920x1080, as before.
- Its opening film has frames that look wrong. The build before was put back for
  one start (boot 93) and draws the same ones at the same places, so they are
  not from this change; later the same day they were found to be
  [the game's own](../issues/2026-12-30-rtx3080-half-life-2-film-frames.md).

## Not covered

- **No game known to use 3.0 shaders has been run.** F.E.A.R., which the owner
  ran on the build before this one, drew without glitches by their account.
- How much a long branch costs where the pixels of a group disagree.
- Whether `vFace` follows the cull mode. Clockwise is front whatever it says, as
  on the other cards.
- Fog under a 3.0 shader, applied after it as on the other cards.
- Float textures and targets, which many 3.0 games want: slice 7.
