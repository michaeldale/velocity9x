# RTX 3080: Portal in DirectX 9 mode is far too bright

Date: 2026-12-30. Machine: M-Y594FB, GeForce RTX 3080 (`10DE:2216`), boot 98,
build `ga102-vs-2`. **Status: fixed on this card the same day (boot 106,
`ga102-srgb-3`): the driver converts sRGB and says so. Every other engine with
DirectX 9 still lacks it.**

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

## Confirmed and fixed

- V9XD9 asks `CheckDeviceFormat` for sRGB reads and writes: on boot 99 all three
  answers were "not available"
  ([report](../probe/ga102-srgb-2026-12-30/boot99-V9XD9.txt)).
- The draws of the bright frame never set `D3DRS_SRGBWRITEENABLE`. So step 1 above
  would have shown nothing: told no, the game leaves the states alone and still
  scales its light up. Told yes, it sets both, from boot 100 on.
- The chip converts by bit 150 of a texture's header, before it filters, and by
  the target format D0h with the write enable at 15B8h (NVIDIA's `clc797tex.h`
  and `clc797.h`). `limits.srgb` claims it, for A8R8G8B8, X8R8G8B8 and DXT.
- V9XD9's `Srgb9` rows, read, write, both and neither, are right to the digit
  ([report](../probe/ga102-srgb-2026-12-30/boot106-V9XD9.txt)).

With that the light was right and a second fault showed,
[float textures locked at a wrong address](2026-12-30-float-texture-lock-address.md).
With both fixed the light in the menu
([picture](../probe/ga102-srgb-2026-12-30/portal-boot105.png)) and a chamber
([picture](../probe/ga102-srgb-2026-12-30/portal-chamber-boot106.png)) is
right. The game takes its HDR path here, with half-float lightmaps.

That was not the whole picture: models were missing in both, which this record
first overlooked ([record](2026-12-30-portal-pixel-shaders-refused.md)).

Half-Life 2 (build 2187) never sets the write state and looks as before.
