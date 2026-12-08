# R7 250: 3DMark03 Game Test 1 draws garbled aircraft, a blocky ground and checkered propellers

Date: 2026-12-08. Machine: the i5-4570 (W9QI5A83) with the Oland R7 250
(`1002:6610`) back in, boot 431. Its V9XHAL.DLL is the released 1.4.1 ati
HAL (1,666,048 bytes, SHA-256 420480FE...27B3, identical to
`releases\1.4.1\velocity9x-1.4.1-ati.zip`). V9XHW.INI: `Direct3DMode=hardware`,
`Direct3DDdi=A`, 1024x768x32 desktop. 3DMark03 3.6.2 was running.

Evidence: Michael's OBS recording `Y:\MWD\videos\obs\2026-12-08 17-48-03.mkv`
(7.9 s, 1080p60, Game Test 1 "Wings of Fury", 3DMark frames 480-623),
frames in
[`../probe/r7-250-3dmark03-gt1-1.4.1-2026-12-08/`](../probe/r7-250-3dmark03-gt1-1.4.1-2026-12-08/).
The recording is the first look at 3DMark03's frames on this card: agent
screenshots cannot see them, and the earlier full runs (1093 on boot 423,
1104 on cabd990c) were judged by their score alone.

## What the recording shows

1. **Aircraft textures are garbage.** Every B-17 and fighter is covered in
   saturated green, magenta, yellow and cyan patches with a block
   structure, in every frame (`gt1-frame503.jpg`, `gt1-frame492.jpg`). The
   shapes and lighting of the models are right; only the texture is wrong.
2. **The ground is a checkerboard.** The terrain below the clouds is laid
   out as large squares of alternating light and dark grey with sharp
   edges, instead of a continuous landscape (`gt1-frame492.jpg`).
3. **Propeller discs draw as grey and yellow squares.** The translucent
   spinning-propeller disc shows as a scatter of opaque grey and yellow
   squares around the hub (`gt1-frame623.jpg`, and around the bombers'
   engines in `gt1-frame503.jpg`).
4. **Some aircraft draw black.** In the turret views the near bomber's
   fuselage and wings, and several distant bombers, are solid black apart
   from a few garbled patches (`gt1-frame530.jpg`).
5. **One geometry spike.** At frame ~500 a dark wedge joins two bombers
   across the top of the screen for a single frame (contact sheet, second
   and third tiles).

Smoke, fire, clouds, sky, tracers and the 3DMark overlay look right.

## Hypotheses (none measured)

- Items 1-3 look like block-compressed (DXT) textures sampled with the
  wrong block layout: the garbage has a block grain and full-saturation
  colours, which is what a BC block decoded from the wrong bytes gives.
  On the Oland, DXT is placed in 1D-thin tiles
  ([2026-11-17-oland-bc-1d-tiled.md](../decisions/2026-11-17-oland-bc-1d-tiled.md)).
  That record measured square BC1 chains only; non-square chains and DXT5
  are listed as unjudged in
  [2026-11-17-oland-texture-shapes-unmeasured.md](2026-11-17-oland-texture-shapes-unmeasured.md).
  A further path worth checking: a DirectX 9 upload that reaches a tiled
  DXT texture without the Lock hook (a runtime Blt or UpdateTexture from a
  system-memory copy) would land linear data in the tiled layout.
- Item 4 may be a missing texture (a refused or unplaced one sampling
  black) rather than the same fault.
- Item 5 is a single frame and could be unrelated.

## Next

- Grab frames with V9XTRACE during GT1 and read V9XPS.LOG's surface
  creations for the formats and sizes of the aircraft and ground textures
  (FourCC, width, height, levels).
- Extend V9XD9 (or V9XD32 T19) with a non-square DXT1 chain, a DXT5 draw
  and a DXT texture filled by UpdateTexture, and judge them on this card.
- Compare with the HD 5450 (Evergreen, same family) and the HD 4600 on
  the same test, by eye in OBS.

Status: open.
