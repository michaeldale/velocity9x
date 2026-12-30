# RTX 3080: Portal in DirectX 9 mode is far too bright

Date: 2026-12-30. Machine: M-Y594FB, GeForce RTX 3080 (`10DE:2216`), boot 98,
build `ga102-vs-2`. **Status: open. The likely cause is that no engine here
converts sRGB; nothing was changed to test it.**

Portal takes DirectX level 81 by itself here (`mat_dxlevel`, read by the owner),
and the owner reported nothing wrong with its colours there. Started with
`-dxlevel 90` its menu is washed out, with HDR off and with Bloom.

One frame, grabbed by the driver at 1024x768
([picture](../probe/ga102-vertices-2026-12-30/portal-dx9-boot98.png)): shapes,
textures and depth are right, and the title and menu text have their usual
colours. Every lit surface is several times too bright, one or two of its colour
channels at their limit, so that greys are yellow.

## The likely cause

From general knowledge of the engine, not from its code or a trace: in this mode
its shaders light in linear space. Textures are read with
`D3DSAMP_SRGBTEXTURE`, light is scaled up to suit, and `D3DRS_SRGBWRITEENABLE`
converts the result. Neither state is read anywhere in `src/display32/d3d`. The
light is then scaled up over colours that were never darkened.

An engine that asks whether formats can be read and written so is told no, which
would be why it chose 81. That was not checked either.

## Next

1. Log the two states in this scene, to confirm that they are set.
2. If so, sRGB for the GA102: in the texture header, in the target's format, and
   in the format list. Other engines with DirectX 9 lack it the same way.
