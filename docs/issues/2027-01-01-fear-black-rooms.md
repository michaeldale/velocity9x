# F.E.A.R.: rooms are black but for the lamps

Date: 2027-01-01. Machine: M-Y594FB, GeForce RTX 3080 (`10DE:2216`), Windows 98
SE, `nvidia` package, boot 159. **Status: reproduced, cause not known.**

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

## Ruled out or not shown

- **Missing occlusion queries**, which black out Episode One with HDR on: `FEAR.EXE`
  has no word of them in it, and with the queries the RTX 3080 has since boot 160 the
  scene is black as before, 11 draws in a frame and none of a room.
- **A format the game asks for and does not get.** Eight questions are answered no at
  the start, for which formats the trace does not say.
- The trace tool saw none of the calls on this game's device.

## Next

Make the trace tool follow this game's device, and compare the scene's calls with what
reaches the driver.
