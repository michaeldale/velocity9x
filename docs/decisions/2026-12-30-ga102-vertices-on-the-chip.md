# RTX 3080: DirectX 9's vertices on the chip

Date: 2026-12-30. Machine: M-Y594FB (remote help), GeForce RTX 3080
`10DE:2216`, Windows 98 SE, `nvidia` package. Boots 97 and 98, builds
`ga102-vs-1` and `ga102-vs-2`. Slice 8 of
[nvidia-ga102-dx8-dx9.md](../plans/nvidia-ga102-dx8-dx9.md), the DirectX 9
half.

## What changed

The engine takes the core's `draw_shader9_vs`, as the GCN and TeraScale ones do.
With it the core claims hardware transform and lighting and vertex shaders 2.0,
and hands over the application's own vertices with a program: its own shader,
or the one `d3d_ffvs.c` makes of the fixed function.

- **The program** is made in `ga102_ps20.c`, whose arithmetic it shares, and
  described in `ga102_vs.h`. A constant found by `a0` comes by an indexed load;
  its row is kept while `a0` stands, a row for each of an instruction's three
  sources.
- **The fetch** is the chip's own: it reads all seventeen element types as they
  lie, so a program does not depend on them but for UDEC3 and DEC3N, whose top
  two bits are not the w Direct3D gives.
- **Clipping, culling, the viewport and flat shading** are the chip's too.
- **Points** are four vertices each, with a corner of their own.
- What a draw reads is copied into the ring first, 256 KB at most. The core
  halves a larger one. Buffers that stay on the card, as GCN has, are not done.

## On the host

3,041 vertex programs, 3,000 of them random, agree with the reference
interpreter in the model. Of fourteen faults put in on purpose twelve were
caught; the other two, a kept row outliving its `a0`, got a test of their own
that catches them.

The tests found one fault in the pixel shaders: `sincos` of a constant built an
invalid program, and the shader was refused. It is made now.

## Two encoders agreeing is not the chip agreeing

Boot 97 drew the first twelve of V9XD9's vertex scenes and stopped at the
thirteenth, the first to read a constant by `a0`: `GraphicsTrap` 01000000, a
shader unit's. The load asked for 16 bytes. Both of Mesa's encoders write that
instruction, bit for bit as ours, and neither says whether the chip takes it.
Two loads of 8 bytes draw the same scene on boot 98. The host model now refuses
the 16.

So the comparison with Mesa's encoders shows that an instruction is spelled
right, no more. Each form that is new has to run on the card before it counts.

## Measured on the card

- V9XD9 ([report](../probe/ga102-vertices-2026-12-30/boot98-V9XD9.txt)) passes
  whole. Its sixteen vertex scenes are drawn by the runtime's software vertices
  and by the card, and no pixel differs by more than 8 in a channel.
- V9XD9 `/hwvs`
  ([report](../probe/ga102-vertices-2026-12-30/boot98-V9XD9-hwvs.txt)): all 86
  rows pass.
- V9XD32 passes.
- Half-Life 2 (build 2187), the opening at 1920x1080:

| Part | Before (`ga102-mem-1`) | On the chip |
|---|---|---|
| Early | 28.5 | 23 to 29 |
| Middle | 19 to 23 | 29 |
| Late | 19.5 | 29 |

  29.3 is every second refresh of the screen, so it may have more in hand. The
  pictures look as before
  ([one](../probe/ga102-vertices-2026-12-30/hl2-boot98.png)). The issue for
  this game put vertices at about 3 % of a frame and expected nothing from this
  slice, which was wrong. That figure was our writing of them; the runtime's
  own vertex work was in the share called the game's. No new profile was taken.

- Portal starts. Before, it
  [crashed in the runtime's processor vertices](../issues/2026-12-30-rtx3080-portal-crashes-in-the-runtimes-vertices.md)
  behind its loading screen.

## Not known

- DirectX 7 and 8 devices still have their vertices on the processor. The core
  offers this path to DirectX 9 alone; Haswell's for the others are different
  entries.
- Vertex shaders 3.0 stay the runtime's.
- What keeping static buffers on the card would add.
