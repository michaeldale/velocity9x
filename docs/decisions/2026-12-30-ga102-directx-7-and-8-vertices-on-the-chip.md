# RTX 3080: DirectX 7's and 8's vertices on the chip

Date: 2026-12-30. Machine: M-Y594FB (remote help), GeForce RTX 3080
`10DE:2216`, Windows 98 SE, `nvidia` package. Boot 99, build `ga102-dx78-1`.
The rest of slice 8 of
[nvidia-ga102-dx8-dx9.md](../plans/nvidia-ga102-dx8-dx9.md); DirectX 9's half is
[its own record](2026-12-30-ga102-vertices-on-the-chip.md).

## What changed

The core has had three ways to give an engine object-space vertices, and until
now only Haswell's took them: `draw_tnl_fvf` (the fixed function),
`draw_shader_tnl` (the same under a 1.x pixel shader) and `draw_vs11` (a
DirectX 8 vertex shader). The GA102's engine takes all three, so the core offers
DirectX 7 and 8 programs its T&L device and DirectX 8 ones vertex shader 1.1.
Each draw is made what a DirectX 9 one is and goes the same way.

- **The fixed function** is `d3d_ffvs.c`'s program, which gained what these need:
  four coordinate sets under a pixel shader, coordinates divided a vertex, and
  points with a size, their own or the state's, that may shrink with distance.
- **A DirectX 8 shader** is turned into DirectX 9's instructions
  (`d3d_vs11_sm.c`).
- **The outputs** are laid out for the pixel program that follows. DirectX 7's
  and 8's read the fog factor in the second colour's alpha, and a combine's reads
  both coordinate pairs in one vector (`ga102_vs.h`, `give`).
- **Flat shading** is the chip's in those pixel programs too, all but the fog.

Blended vertices and user clip planes stay on the core's processor path, as
they do on Haswell for the first. OpenGL is not told of any of this.

## On the host

Every fixed-function program is run in all four layouts against the T&L
reference, and every 1.1 shader of Haswell's tests against the interpreter.
Fourteen faults were put in on purpose. Thirteen were caught at once; the other,
the order of the sets in a combine's vector, is caught since the sets are also
tried in another order.

They found a fault in yesterday's code: `m3x3 r5, v3, r4`, whose destination is
a row of its own matrix, overwrote the row before it was read. DirectX 9's
shaders had it as well. Only the first row had been compared.

## Measured on the card

- **V9XTNLP** ([report](../probe/ga102-vertices-2026-12-30/boot99-V9XTNLP.txt))
  draws each scene with the runtime's software vertices and with the driver's.
  All pass; the three skipped are matrices blended by index, which no engine here
  claims.
- The card did that work: 5,392 triangles of the fixed function and 2,931 under
  vertex shaders. The processor had five draws of the first and 256 triangles
  of the second, the blended and the clipped scenes, as meant.
- V9XD32 and V9XD9 pass.
- **3DMark 2001 SE**, its saved settings at 1024x768 in 32 bits: 13,108, and
  13,104 with frames grabbed out of it, from 8,610 on boot 96. The vsync
  setting's effect in it is still unreviewed. The card drew some 614
  million triangles under vertex shaders in the first of these; the processor
  214,424, all of them with a projected texture, which the core keeps there. The
  [frames](../probe/ga102-vertices-2026-12-30/3dmark2001-boot99.jpg) of the
  three games and of Nature look right.

## Not known

- No DirectX 7 game has been run on this build.
- What keeping static buffers on the card would add.
