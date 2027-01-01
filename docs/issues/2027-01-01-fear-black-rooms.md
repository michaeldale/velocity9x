# F.E.A.R.: rooms are black but for the lamps

Date: 2027-01-01. Machine: M-Y594FB, GeForce RTX 3080 (`10DE:2216`), Windows 98
SE, `nvidia` package, boots 159 and 160. **Status: a fault that explains it is found and
fixed in the core, for every card; the game has not been run with the fix, since its PC
stopped answering. So the cause is likely, not proven.**

The owner: the game is dark or its textures are missing, in the opening scene of a new
game; their Radeon X850 XT shows it right. Its built-in benchmark looked right to them
before.

Menus, the loading screen and the credits are right. In the scene after the credits
three ceiling lamps are seen and nothing else
([picture](../probe/fear-2027-01-01/lamps-only.jpg),
[draws](../probe/fear-2027-01-01/lamps-only-draws.txt)).

What the frame's draw list shows:

- None of its draws is lost.
- There is no draw of a room in it at all: the lamps, two rounds of whole-screen passes
  that write a light's mask into a second target's alpha and bring it back, and that is
  all. The game did not send the walls, or sent them in a way the list does not see.

`+runworld Worlds\Release\Intro` starts the scene without the menus; ten moments over
two minutes were all black, or the lamps alone.

## What is likely the cause: ValidateDevice

The game's materials are effects of Microsoft's D3DX library, which asks the device
whether each technique of an effect can be drawn (`ValidateDevice`). A trace of the
game's calls has 52 vertex layouts of a position and eight coordinate sets, none of
which is a layout of the game's own. Each is followed at once by the start of a state
block, and there the trace loses the device. That is taken to be D3DX's check; the call
itself was not seen.

The driver answered that question by the texture stages even under a pixel shader, which
takes their place. V9XD9's `Validate9` (new) asks it under a shader for each of the 676
pairs of operations in the first two stages:

| | Refused before | After |
|---|---|---|
| i5-4570, HD 4600 | 102 | 0, boot 728 |
| t630, GCN 3 | 102 | not run |
| HD 5450, TeraScale 2 | 102 | not run |

([before](../probe/fear-2027-01-01/i5-4570-before-V9XD9.txt),
[after](../probe/fear-2027-01-01/i5-4570-after-V9XD9.txt).) Under a pixel shader it
answers one pass now.

A program that drops the material of a refused technique then draws nothing of it. The
lamps would pass and a material that is lit would not.

## Ruled out

- **A call that fails.** None does, in a whole run to the scene.
- **Shaders or materials that do not load**: the game's own log (`+ErrorLog 1`) names
  two materials and three sounds that are not in its files, and no shader.
- **Quality levels**: with the material, light and shadow levels and the textures at
  their lowest the scene is as black.
- **What the card claims**: pixel shader 2.0 for 3.0, and then that with the usual
  figures of the time for stages, streams, vertex types and the largest index, all given
  to the game by the trace tool in place of the driver's. No change.
- **Occlusion queries**, which black out Episode One with HDR on: as black with them,
  boot 160.

## The stop

On the run that also watched the FPU after each call, the PC stopped answering, and
needs its owner. Whether the tool, the driver or the game did it is not known.
