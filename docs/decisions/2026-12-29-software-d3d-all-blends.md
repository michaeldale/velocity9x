# Software Direct3D offers every blend: 3DMark 2000 is lit like the hardware's

2026-12-29, i5-4570 on the `vbe` package, build `b59dfe6e0`, boot 692, 1024x768x16.
Evidence: [vbe-blends-2026-12-29](../probe/vbe-blends-2026-12-29/). Follows
[the texture alpha fix](2026-12-29-software-d3d-texture-alpha.md), which left a muzzle
flash in a black box.

## The change

The CPU rasterizer has had all eleven blend factors on either side since the OpenGL
work. Direct3D was told of three source and two destination factors, and other pairs
were skipped. The caps now claim all eleven, and BOTHSRCALPHA and BOTHINVSRCALPHA on
the source, which `v9x_d3d_state_blend_pair` spells out.

## Measured

- **V9XD32** T20: the ZERO with SRCCOLOR lightmap pass is now offered and passes
  (`T20Expected` 0 to F000, all four in `T20Ok`). Its colours read half of what they
  did, which is that pass's design. No verdict got worse; T16 fails as before.
- **3DMark 2000**, 20 frames saved by the driver (`helicopter.jpg`, `adventure.jpg`):
  no black box in any. The ground is lit: sand, snow and shadows where the frames
  before were one dark green. The town's lamps glow.
- **Against the HD 4600's own 3D** on the same PC (`hd4600-pass2.jpg`): the lighting
  looks the same by eye. Dark round puffs in a software frame, 8.1 s into the second
  pass, are the smoke of falling wreckage, which the hardware draws as trails at 7.6
  and 8.8 s. At 4 frames a second there are fewer puffs to a trail.

So the missing light was the larger fault. It had been in every software frame of
3DMark 2000, and nobody had compared one with a hardware frame.

## Not shown

- The muzzle flash itself is not in any of the 20 frames, so it was not seen right,
  only the box not seen again.
- Distant trees look less faded into the haze than the hardware's. The software engine
  claims no fog. Not looked into.
- The two renderers' frames are not of the same instant; nothing was compared pixel by
  pixel. No game was run, and no other card.
- **It is slower.** 3DMark's own counter, in the saved helicopter frames, reads 4 frames
  a second in the first pass against 6 to 7 before this change, and 3 to 4 in the
  second against 5 in the one frame there is. The likely reason is the light pass,
  which was not drawn before. Read off the frames, not timed.

The PC was put back and matches (boot 693).
