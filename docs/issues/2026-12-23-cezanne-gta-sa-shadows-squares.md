# Cezanne: GTA San Andreas character shadows are flickering squares

Date: 2026-12-23. M-VEYK4N (Ryzen 9 5900HX, `1002:1638`, GitHub issue 27).

Status: FIXED, confirmed by the owner in the game at boot 313
([record](../decisions/2026-12-23-gcn-ring-waits-before-sampling.md)). The
squares were seen only on main, but the missing wait dates from `390f9dfa`
(2026-11-18) and is in the releases since.

## Reported

By the owner at boot 310, on `d8e91116`, with the characters right again:
"Instead of shadows it shows changing squares", "now its grey squares and
flickering". The shadows were right in the older driver.

## What the game does

From the draw log of boot 309: the character is drawn black on white into a
128x128 texture, inverted in place, copied to a 64x64 one, passed back and
forth between two, darkened at its rim, given a black border, and laid over
the ground as one less the texture's colour. Each step samples what the step
before drew.

## Cause

The driver flushed each step's target before the next sampled it, but the
GPU's command processor did not wait for that flush. On this chip the small
copies read the old contents. V9XD9 `/hwvs` now rebuilds the chain
(`HwvsShadow`, `SwvsShadow`): wrong in all 8 frames before the fix, in none
after.

## Closed, boot 313

The owner: "Yes It's working", "I see clear shadows". They also say the game
feels smoother and that a small stutter they always had is gone. Nothing was
timed, so that is their account only.
