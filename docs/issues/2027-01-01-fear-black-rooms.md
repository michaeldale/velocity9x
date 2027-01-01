# F.E.A.R.: rooms are black but for the lamps

Date: 2027-01-01. Machine: M-Y594FB, GeForce RTX 3080 (`10DE:2216`), Windows 98
SE, `nvidia` package, boots 159 to 163. **Status: fixed for every card, and seen right
in the game on boot 163. The game is then very slow in its second scene, which is open.**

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

## The cause: dithering, which the driver did not claim

The game's materials are effects of Microsoft's D3DX library. For each technique of each
material the game asks `ID3DXEffect::ValidateTechnique`, and one that is refused is
given its fallback or nothing. D3DX applies each pass and asks the device
(`ValidateDevice`; the code of `d3dx9_27.dll`).

The runtime answers that question itself first. It compares every render and sampler
state with the card's caps, and returns `80004005` for one the card does not claim,
without asking the driver (the code of `d3d9.dll` 4.09.00.0904). `D3DRS_DITHERENABLE` on
needs `D3DPRASTERCAPS_DITHER`, and every engine but the Matrox one left that bit out.

In the game on boot 162, with `ValidateDevice` caught in the runtime's own code, 239 of
266 questions were refused. In a second run the states were written down for 17 of them:
dithering was on in all 13 refused and off in all 4 accepted ([one of
each](../probe/fear-2027-01-01/refused-and-accepted-states.txt)).

`v9x_d3d_caps8_raster` claims the bit for every engine now, for DirectX 8 and 9. No engine
dithers any more than it did.

| RTX 3080 | Boot 162, before | Boot 163, with the bit |
|---|---|---|
| V9XD9 `Technique9`: D3DX's calls, dithering on | 36 of 36 refused | 0 refused on hardware and mixed devices |
| The briefing scene | lamps at most | [drawn whole](../probe/fear-2027-01-01/briefing-room-boot-163.jpg), 328 shader draws a frame |

V9XD9 passes, and V9XD32 at 32 bits. At 16 bits V9XD32's T26 gets no device, as it did
before this change. No other card has been run with it.

On a software vertex device `Technique9` still has four refusals, all `8876086C`: a
`vs_1_1` with an input the layout lacks. That is a rule of the runtime's own.

## Still slow

The next scene, in the car, is drawn right at about 1.3 frames a second (frames 27000 to
27295 in 231 seconds, 1024x768). The briefing room ran at about 35. Not looked into.

## The first explanation, wrong

The driver did judge `ValidateDevice` by the texture stages under a pixel shader, and
answers one pass there since 7d9044766 (V9XD9 `Validate9`: 102 of 676 pairs of
operations refused before, 0 after, on the [i5-4570](../probe/fear-2027-01-01/i5-4570-after-V9XD9.txt)
and the RTX 3080; the t630 and the HD 5450 not run since). That was a fault, but not this
one: with it mended, on boot 162, the rooms were as black. The runtime never got as far as
asking.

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

- **The lighting**: with the game's own `+Light_AddAmbient 1` at full white the scene is
  as black.
- **Dithering claimed through the trace tool** changed nothing either, which misled: the
  runtime rewrites the device's table as D3DX records its state block, and inside
  `ValidateDevice` it read the driver's own caps.

## The stop

On the run that also watched the FPU after each call, the PC stopped answering. Its
owner found the game's picture on screen, black and seemingly frozen. Whether the tool,
the driver or the game did it is not known. The watch is no longer built in.

V9XD9 faulted once as it ended, its results written (boot 162, EIP `75D91F93`, in no
module). It ended cleanly in the other two runs that day.
