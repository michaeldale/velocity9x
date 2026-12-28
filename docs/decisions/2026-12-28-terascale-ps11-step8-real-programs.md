# TeraScale pixel shaders, step 8: Nature and UT2004 on an HD 5450

Date: 2026-12-28. Machine: W9QI0DAD, HD 5450 (Cedar, 1002:68F9), Windows 98
SE. Plan: [ati-terascale-ps11](../plans/ati-terascale-ps11.md). Files:
[w9qi0dad-cedar-real-programs-2026-12-28](../probe/w9qi0dad-cedar-real-programs-2026-12-28/).

Two builds, both `6e7c0192-dirty`, 9 of 9 files hash-checked: boot 176 with
DirectX 8 opened on the sibling chips, boot 177 with 24-bit depth added. The
desktop was at 1024x768x16 for the programs and VSync=2, as Michael had it.

## Result

| Program | Boot | Outcome |
|---|---|---|
| 3DMark 2001 SE, Nature alone, 1024x768x32, Z16 | 176 | two runs to the end, frames right by eye |
| UT2004 demo, its own settings (32 bpp) | 176 | stopped at launch with a runtime error, no draw |
| UT2004 demo, 16 bpp | 176 | botmatch to the end, frames right by eye |
| UT2004 demo, its own settings (32 bpp, D24X8) | 177 | botmatch to the end, frames right by eye |
| 3DMark 2001 SE, Nature alone, now Z24 | 177 | one run to the end, frames right by eye |
| 3DMark 2001 SE, default benchmark, Z24 | 177 | ran to its score, 3743 (recorded, not compared) |

In every run: no engine timeout, no texture refused, no kernel refused, no
triangle dropped, and no new entry in the draw refusal counters.

## UT2004 needed 24-bit depth

At its own settings the demo asks for an X8R8G8B8 back buffer and D24X8. This
engine published D16 only. The demo then stopped with "This application has
requested the Runtime to terminate it in an unusual way" before its first
draw, its log cut short because it is buffered.

GCN did the same until it got Z_24
([record](2026-11-20-gcn-z24-depth.md)), so that was tried first. A copy of
the demo's settings with `Use16bit=True` ran the whole botmatch on the same
build, which put the fault in the 32 bpp device setup and not in the shaders.

The Evergreen engine now has 24-bit depth in the low bits of 32-bit cells:
`DB_Z_INFO` FORMAT Z_24 (2), the same 1D tiles, whole-buffer fills by the DMA
engine and part fills as a draw, both on the 24-bit scale. DirectX, OpenGL
and Glide all read the same limit. Every chip on this engine has it, Trinity
included, since depth does not depend on the shader core.

| Check on boot 177 | Result |
|---|---|
| V9XD32, default and `/bpp16` (16-bit Z) | PASS, 0 failures |
| V9XD32 `/z24` and `/bpp16 /z24` | PASS, 0 failures |
| Clear read back through Lock, `/z24` | all 307,200 cells `00FFFFFF` |
| T5, which tells 24-bit depth from 16 | red with `/z24`, green without |
| V9XGLP, V9XGLIDP | PASS; OpenGL now lists 24-bit depth |

A program that reads or writes single depth values through Lock would see
them in tile order, as it already did with Z16. GCN converts them and this
engine does not. Neither program here does that.

## Nature

About 65 s a run. Trees, grass, bridge, fisherman, butterflies, mountains,
stream and lake look right in 23 scene frames over three runs. There was no
reference picture. In the default benchmark one more Nature frame, Car Chase,
Dragothic, Lobby and both pixel shader tests look right too. Frames facing the sun go nearly white. On boot 176 two of
them (16.80 s and 27.24 s) were first taken for a fade between scenes. On
boot 177 frames at 45.24 s and 51.42 s show the glare growing from the sun,
so glare is the better explanation; it was not compared with another card.

**The water is a bump-mapped cube reflection.** Its shader, from V9XPS.LOG,
is `tex t0; texm3x3pad t1,t0; texm3x3pad t2,t0; texm3x3vspec t3,t0`, with t3
the colour. That answers what step 6 left open: Nature does sample a cube
through a bump map, and the lake shows sky and shore, broken by ripples.

## UT2004

DM-Rankin botmatch, 12 bots, 800x600 full screen, Direct3D 8 renderer. Nine
frames at 16 bpp and ten at 32 bpp: walls, floor, characters, weapon beams,
sparks and lights look right, with no hole or wrong block.
The game writes its own 1.1 shaders. In the 32 bpp run 874,424 triangles were
drawn by them and none dropped, 20,035 of its draws fogged. It asks for DXT5
cube maps and for DXT textures throughout, and none was refused.

Its benchmark gave 26.55, recorded and not compared. The audio line in its
log, "Audio initialization failed", has nothing to do with the display.

## DirectX 8 on the sibling chips

Every VLIW5 Evergreen and Northern Islands chip now offers DirectX 8 pixel
shaders: HD 5570, 5770, 6450 and 7470 join the HD 5450. The plan had
asked each to pass V9XD32 on its own card first. Michael's rule is that a
design gets a feature on every chip of it, so that gate is gone. The chips
differ in thread and stack sizes, the vertex cache and high addresses, and
the engine already handled all of those.

**Only the HD 5450 has run any of this.** Not the siblings, and not Trinity's
24-bit depth.

Steps 5 to 7 said the HD 7570 stayed without DirectX 8. That was wrong: it
uses Cedar's own engine hook and has claimed it since step 5's build. Those
records are corrected.

## Not done

- The HD 2000 to HD 4000 engine (R6xx, R7xx) still publishes 16-bit depth
  only, so UT2004 at 32 bpp should stop there in the same way. Not tried.
- No sound was heard or judged, and no game was played by hand.
- The frames are 3DMark's and the game's art and are not committed.

## Checks

The host tests were changed first and seen to fail to build without the new
field and argument. Then `build-host.ps1` passed and `run-checks.ps1
-SkipHostTests` passed.
