# Cezanne: GTA San Andreas quits at its start when its resolution is the desktop's

Date: 2027-01-01. Status: open, cause unknown; a way round it is known. M-VEYK4N, Ryzen 9 5900HX,
`1002:1638`, desktop 1024x768x16.

## Reported

The owner, minutes after `ae7dc24f5` went in over `07b61abbe`: "GTA San Andreas doesn't start", and that
everything had worked the day before. Deleting the game's settings file (`gta_sa.set`) cured it.

## Measured, the game started by the agent, 11 to 14 s each

The settings file holds the resolution as a number, 16 (1024x768x32) in the old file and 15 (800x600x32) in the
new one. That number alone decides; the rest of the old file is harmless.

| Driver | Desktop | Game | |
|---|---|---|---|
| `ae7dc24f5` | 1024x768x16 | 640x480, 800x600, 1280x1024 | runs |
| `ae7dc24f5` | 1024x768x16 | 1024x768 | **quits** |
| test build | 800x600x16 | 1024x768 | runs |
| test build | 800x600x16 | 800x600 | **quits** |
| test build | 1024x768x32 | 1024x768 | **quits** |
| `07b61abbe` | 1024x768x16 | 1024x768 | **quits** |
| `07b61abbe` | 800x600x16 | 800x600 | **quits** |
| `68abe683a` | 1280x1024x16 | 1024x768 | runs |

So it quits exactly when its width and height are the desktop's, whatever the depth, and **the driver of the
day before does the same**. Why the owner did not meet it then is not known.

## Killed

- The longer mode list, the user clip planes, the copy of the locked screen: a test build (`c1b664ce1`,
  `gtatest.py`) switched each off by a file; it quits with all three off. The first version of this record
  suspected them.
- Direct3D 9 refusing the mode: `D9DEV` makes the same full screen device at all four sizes on this PC and on
  the HD 5450, with a second depth buffer, Present and Reset.

## What the failing start does

Flip chain, depth buffer, Direct3D context, a few batches, then a second depth buffer of the screen's size, and
everything is taken down. A good start makes its effects texture there instead (2048x1024 at 1024x768). No
request is refused. The fault Windows shows (`KERNEL32` at `bff8ac13`) comes later, in the game's own clean-up.

## Next

What the game asks of Direct3D 9 between the context and the second depth buffer, by a `D3D9.DLL` that writes
the calls down. Whether another card does it too is unknown: none of our PCs is known to have the game.

Files: [`../probe/cezanne-gta-sa-quits-2027-01-01/`](../probe/cezanne-gta-sa-quits-2027-01-01/).
