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

## Investigation, same evening (boots 432-434)

**Cause of items 1-3: DirectX 9's TEXBLT wrote DXT blocks as rows into
tiles.** At DDI 9 the runtime uploads a managed texture with the DP2
TEXBLT op (0x26 in this run's V9XD7.LOG), never through Lock. The
Oland places every DXT level in 1D-thin tiles and converts only in its
Lock/Unlock hook (`d3d_vi.c`). The core's TEXBLT (`d3d_core.c`)
copied rows at `fpVidMem` + row × `lPitch`, so each row of blocks landed
across the tile order. 3DMark03 made about 2,000 DXT1/DXT3/DXT5
textures this way, almost all as one surface (`surf-pf-placed` dwSCnt
1). V9XD32's T19 DXT rows pass because they run on DirectX 8, which
uploads through Lock. No probe covered DXT through TEXBLT.

Fix: `v9x_vi_3d_bc_write_blocks` (`vi_3d.c`, host test
`test_bc_write_blocks` written first and failing against a stub) writes
a rectangle of rows into the measured tile order. A new engine op,
`texture_write_cells` (appended to `V9X_D3D_ENGINE_OPS`, set for the
Oland only), lets TEXBLT hand an engine the cells of a level it does
not keep in rows. Gen3 also answers DDI 9 but keeps DXT linear. The
HD 4600 tiles DXT but answers DirectX 9 at DDI 8, where uploads go
through Lock.

Measured (boot 432, HAL built from this tree): the first eight
`texblt-cells` lines (`dxt-fix-texblt-cells.txt`) show the source's
`lPitch` is its row pitch of blocks (512-wide DXT1: 0x400, 128 blocks of
8 bytes), as the core assumed. A mip chain of real surfaces (32 down to
2) goes the same way. V9XTRACE grabs (`dxt-fix-grab-flip600.jpg`):
- the propeller discs draw as a translucent blur with a yellow tip ring;
- the block grain is gone from the aircraft.

Boot 433's grabs show the ground as continuous terrain, no checkerboard
(`cube-fix-grab-flip900.jpg`).

**Cubes: TEXBLT copied only the +X face.** A TEXBLT names a cube's +X
top, and the DDK has the driver copy every face. DDI 8 and 9 handle
entries hold copies of the surface with no attachments (the "held"
surfaces), so the other faces could not be found at TEXBLT time.
- Each held cube's +X top now also records its five other faces'
  handles as CreateSurfaceEx saw them.
- TEXBLT copies each face's chain through them.
- `cube-texblt-face` (`cube-fix-texblt-faces.txt`): the first TEXBLT of
  a cube found handles not yet in the table (copied 0); later ones copied
  every face (copied 1).

**No visible change came of it.** Boot 434's grabs
(`cube-fix-grabs-sheet.jpg`, `cube-fix-grab-flip1200.jpg`) still show
every aircraft in smooth rainbow colours, its markings showing through.

**Item 4 not seen again.** No black aircraft in the boot 433 and 434
grabs. Item 5's spike was a single frame and was not looked for.

Scores, recorded only: 1020 (boot 433) and 1017 (boot 434), full runs,
no errors (`cube-fix-score.png`).

## What is left: the rainbow aircraft

The white paper's Game Test 1 aircraft are a quad-textured
fixed-function material: colour map, gloss map and two cube maps
(reflection and lighting), with MODULATE2X required. The Oland claims
two texture stages and no MODULATE2X (`v9x_d3d_vi_oland_limits`:
`texture_stages` 2, `modulate2x` 0). A lighting cube holds vectors, and
drawn unmodulated it looks like this. The suspicion, unmeasured, is that
the material's passes are combined wrongly on a two-stage engine without
MODULATE2X, so the cube's output reaches the screen raw.

## 2026-12-09: the stages, then the cube faces (boots 437-439)

**The stage suspicion was wrong.** A measurement HAL logged one record per
new stage combination at fixed-function DDI 8/9 draws using more than
stage 0, stage 3 included (`face-fix-stages-and-attach.txt`, `ff-`
lines). The aircraft are two two-stage passes, with stages 2 and 3
disabled:
- colour texture SELECTARG1, then MODULATE by a cube on stage 1 (3-float
  coordinates), blending off;
- a cube alone on stage 0, blended SRCALPHA/INVSRCALPHA.

**Cause: five of six cube faces were never uploaded.** CreateSurfaceEx
enters a surface's attachments in the handle table but skipped every
mip-mapped surface attached to a mip-mapped one, to leave out lower
levels. A mip-mapped cube's other face tops are exactly that: `cube-attach`
shows +X (`00401808`) carrying -X..-Z with the same caps and caps2
8200h..0A00h, no MIPMAPSUBLEVEL. Their handles were never entered, so the
face copy added on 2026-12-08 found nothing on a cube's first TEXBLT
(`copied 0`, `cube-fix-texblt-faces.txt`). A cube uploaded once kept five
faces of stale video memory: the rainbow. The one cube seen copied whole
then was a later, unrelated texture reusing handle 18h.

Fix (`d3d_core.c`, `v9x_d3d_cube_face_top`): the walk skips only
surfaces that are lower levels, so a cube's face tops are entered.

Measured, boot 438 (HAL `B94E6608...`, the fix with the stage log):
- every face of the first TEXBLTs is copied (`copied 1`,
  `face-fix-texblt-faces.txt`);
- the grabs show the B-17s in polished metal reflecting sky and ground,
  olive wings, yellow nose and markings, no rainbow
  (`face-fix-grab0.jpg` to `grab2.jpg`).

Boot 439 (HAL `777ACD8E...`, a further log) shows each face's chain
copied whole: 6 levels a face, for a 32x32 A8R8G8B8 cube and a 32x32
DXT1 cube, the levels in level-major order as `v9x_vi_3d_cube_layout`
places them (`face-fix-levels.txt`).

## What is left: speckle on minified reflections

Edges, engine cowlings, the nose glass and distant aircraft still
shimmer green and purple (`face-fix-grab0.jpg`, `grab1.jpg`); the large
flat surfaces are right. Those are the samples that take a cube's lower
levels. `vi_3d.h` says of the cube layout that on the Oland only level
0's faces have been read back, never a smaller level. The suspicion,
unmeasured, is that the sampler addresses a cube's lower levels
somewhere other than where `v9x_vi_3d_cube_layout` places them.

## 2026-12-09, later: the cube's lower levels measured (boots 440-441)

V9XSICP gained `/ps11:10` (CubeMap): an 8x8 A8R8G8B8 cube of four levels
over memory whose dwords each hold their own index, sampled as TYPE CUBE
at one face (`/cfN`) and one forced level (`/clN`), every drawn pixel
naming the dword it read. Run outside the HAL on a fresh boot, before
anything used Direct3D: a CP the HAL has started is refused
(`ENGINE-NOT-AS-READ`), as it should be.

Boot 440, 24 runs (`cubemap-sicp\cubemap\`):

| Level | Sampler reads from (bytes) | Layout placed it at | Face stride, rows |
|---|---|---|---|
| 0 | 0 | 0 | 512, 16 dwords: match |
| 1 | 4096 | 3072 | 256, 16: match |
| 2 | 6144 | 4608 | 256, 32: match |
| 3 | 8192 | 6144 | 256, 64: match |

Each level takes eight face slots, not six: the T#'s POW2_PAD, set once a
texture has levels, pads the array of six faces to a power of two. Faces
and rows within a level were right; every level below 0 was read two
slices early, which is the speckle on minified reflections.

Fix: `v9x_vi_3d_cube_slots` (`vi_3d.c`, host test first, failing): 8
slots a level for a cube with levels, 6 for one level.
`v9x_vi_3d_cube_layout` and `v9x_d3d_vi_create_cube`'s DXT path both
step by it. The DXT cube follows the same rule without a measurement of
its own. The rule is in the shared GCN code (`d3d_vi.c`), so Carrizo and
Mullins take it too; not run on them.

Measured:
- Boot 440, the probe rebuilt against the fixed layout: all 24 faces and
  levels land where it says, 1920 of 1920 pixels each
  (`cubemap-sicp\cubemap2\`).
- Boot 441, HAL `A89859E8...` from this tree: Game Test 1's frames 743 and
  893 show the B-17s in clean aluminium, no shimmer on cowlings, nose
  glass or distant aircraft (`slots-fix-grab0.jpg`, `grab1.jpg`).

The 4570 is left on that HAL.

Status: fixed. Blocky DXT textures, checkered propellers, rainbow aircraft
and the speckle on minified reflections all measured gone on the R7 250.
Item 5's one-frame spike was not looked for.
