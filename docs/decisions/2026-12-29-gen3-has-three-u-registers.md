# Gen3 has three unpreserved registers, not four

Date: 2026-12-29. Machine: the netbook (GMA 950), Windows 98 SE, boots 534 to
539. Closes what was left of
[3DMark03's white areas](../issues/2026-12-22-gen3-3dmark03-white-areas.md).
Evidence: [`../probe/gen3-three-u-registers-2026-12-29/`](../probe/gen3-three-u-registers-2026-12-29/).

## The fault

3DMark03's Game Test 2 drew its lights on smooth surfaces: no texture, no
bumps, some frames solid white.

`i9xx_fs.h` said the fragment program has four U registers, U0 to U3. Nobody
had measured it. The 1.2 to 1.4 lowering kept every arithmetic result in U3
until it was stored. The part has three:

- read by the very next instruction, U3 gives what was written, so most
  programs worked;
- after any other instruction it gave zero. The lowering clears a register
  written under a mask for the first time, and that clear came between.

So `dp3_sat r3.x, ...` stored zero, and the light no longer followed the
texture or the bump map. Mesa's i915 driver allows three (`utemp_flag` starts
at `~0x7`; recalled, not looked up).

## How it was found

Each of these was measured on the card and is **not** the cause:

| Hypothesis | Killed by |
|---|---|
| Textures missing, small, or of a wrong format | a log of every texture under each shader: all bound, full size |
| Clamped instead of wrapped | the sampler words and the vertices of the failing draws |
| The order the coordinate sets are declared in (2, 4, 1, 0, 3) | V9XD9 `Sets9Ps14Order` and `Sets9Ps20Order` pass |
| A lookup after arithmetic | `Sets9Ps14Late` passes |
| The texture, bump map or coordinates themselves | a driver that showed each alone: all three right |

Then the game's own shortest light program, put in V9XD9, failed: black where
red was due. Cut down, a lone `mul` or `dp3` into a fresh register read zero,
while a plain copy into one did not.

## The fix

Results wait in R14, which the texture instructions use only for themselves.
An oDepth result goes to U0. The encoder's count is three, so a fourth is
refused: with that alone, 195 host checks failed.

## Measured

- `Sets9`, new in V9XD9, passes on the netbook (boot 539). Every other verdict
  is as before.
- Six complete Game Test 2 frames show rusted walls, grating, crates and
  armour with their bumps.

- 3DMark03 then ran to its end, 48 (51 before; recorded, not judged). Three
  complete frames each of Game Tests 3 and 4 from that run look right: the
  trolls and their cave lit and bumped, and Mother Nature's sky, sun, stream
  and reflections. The stream's frame agrees by eye with
  [Haswell's](../probe/haswell-3dmark03-2026-12-11/gt4-mother-nature-frame.png).
- The black sky and stream seen on boot 532 are gone. That screenshot had no
  status bar. Whether it was an unfinished frame or this fault was not
  separated.
- The merge with main, `a617d60b7`, built clean, on boot 542: nine of nine files
  match, V9XD9's verdicts are boot 539's, and V9XD32's are 1.13.1's with main's
  new T26 passing at DDI 6. V9XGLP, V9XGLIDP, V9XR3DP, V9XWPRS and V9XFBCMP
  pass. 3DMark03 and the games were not run again on it.

## Not covered

- The host model accepted U3, as the encoder did, so it could not have caught
  this. It is now refused before the model runs.
- The other Gen3 machines take the same code; none has run it.
- The 1.1 path at DirectX 8 (`i9xx_ps11.c`) uses U0 only and was not affected.
