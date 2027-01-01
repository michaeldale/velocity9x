# GeForce GT 630 (GF108): OpenGL and Glide on the card, and DirectX 7 and 8 vertices

Date: 2026-12-31. Machine: M-WR8B90 (GF108 10DE:0F00, i7-3770, Windows 98,
DirectX 8.1), boots 56 to 59. Evidence:
`docs/probe/gt630-opengl-glide-vertices-2026-12-31/`. The first two parts of Phase 6 of
[the plan](../plans/nvidia-gf108-gt630.md). Before it:
[Direct3D](2026-12-31-gf108-direct3d.md).

## Result

| Test | Before | After |
|---|---|---|
| V9XGLP (OpenGL), 16 and 32 bpp | not offered | PASS |
| V9XGLIDP (Glide), 16 and 32 bpp | not offered | PASS, 0 failures |
| V9XD32, 32 bpp, 16- and 24-bit depth | PASS, no T&L device | PASS, T18 (hardware T&L) too |
| V9XD32, 16 bpp | T26 alone fails | the same |
| 3DMark 2001 SE, 1024x768x32; after with two frame grabs | 2588 | 5002 |
| The same with nine frame grabs | 2167 | 4452 |
| Quake 3 demo, demo001, 800x600x16 | not offered | 44.2 fps, right |
| Rollcage demo, its Glide build | not offered | right |

The probes are the final build's (boot 59). 3DMark and Rollcage ran on the one
before it (boot 57), which differs only in when a clear waits on other cards.

Frames of all three programs were looked at. 3DMark's Dragothic opens as dark
with software T&L as on the card. In Car Chase one frame at 19.3 s has nearly
white ground and a black hill. With software T&L the same moment is a
full-screen glare from an explosion, so it is taken for that light; the two
were not matched frame for frame.

No engine timeout and no refused batch in the first of the two 3DMark runs,
whose counters were read; 730 million triangles since that Windows start. None
in Rollcage's 73,000 flips either.

## OpenGL and Glide

Both draw through the shared render interface, which asked nothing of the
engine it did not already do for Direct3D: `d3d_ga102_map.c` had taken the
interface's scissor, write mask and combines from the start. What was missing:

- the interface's own refusal of this engine, and the 16-bit driver's answer
  to OpenGL's discovery;
- the engine's name and what textures it takes (`V9X_R3D_ABI_ENGINE_GF108`),
  on the GeForce 210's terms: video memory, powers of two.

One thing was changed for speed. A clear went to the linear target, so the
tiled copy the engine draws in was given back, waited for and loaded again
each frame. It now goes into that copy, as Direct3D's Clear2 already did. A
clear that writes only some channels still takes the old way.

The RTX 3080 has the same engine code and stays refused: its PC was offline,
and nothing is offered on it that has not run there.

## Vertices

The RTX 3080's translator (`ga102_ps20.c`) turns the fixed function's and
DirectX 8's vertex programs into the chip's. It gives each shader register four
of the chip's, up to 253. This chip has 63.

`gf108_vs.c` compiles that source against a second encoder that only writes
down what is asked. When the program ends it leaves out what nothing reads,
fetches an input where it is first used, and gives each value a register only
while it is needed. A vertex program here has no branches, so one pass back and
one forward are enough. A program that still needs too many is refused.

New in the Fermi encoder, from Mesa's `nv50_ir_emit_nvc0.cpp`: the step before a
power of two, a sine or a cosine; a float to a whole number; a constant by a
register.

Two differences of the class were found by looking up every method in
cl9097.h before the card saw it. The later chip is told a vertex stream's and an
index buffer's size. This one is told the address of the last byte (1F00h, and
17D0h beside the index buffer's start at 17C8h).

Checked before the card:

- 4,169 programs, about a thousand of them random, against the same reference
  interpreters as the RTX 3080's, in a model of the instructions written from
  envytools' tables. All match; the longest is 1,060 words and none was refused
  for registers.
- The header names exactly the inputs and outputs a program uses.

## Lost, and owed

- Vertices of DirectX 6 and older programs, and OpenGL's, stay with the CPU:
  those programs, or the OpenGL driver, transform them before they reach the
  engine.
- Constants past the end of the buffer by `a0` read zero in the model. That is
  taken from the later chip and was not measured here.
- A person's look at the monitor.
- The rest of Phase 6: bilinear and mipmap checks, the engine clock, 1440x900.
  Done the same day ([record](2026-12-31-gf108-clocks-filters-and-1440x900.md)).
