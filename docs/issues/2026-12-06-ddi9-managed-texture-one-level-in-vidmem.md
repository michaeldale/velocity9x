# A DirectX 9 managed mip texture reaches video memory as its top level alone

Date: 2026-12-06. Machine: the i5-4570 with the R7 250 (Oland), Windows 98
SE, DirectX 9.0c, the ati family (GCN engine, `d3d_vi.c`). Found by V9XD9's
`Sm3LodDeriv` row while proving slice 5d of
[`directx9c-shader-model-3.md`](../plans/directx9c-shader-model-3.md).
Evidence: [`docs/probe/ps30-lod-deriv-oland-2026-12-06/`](../probe/ps30-lod-deriv-oland-2026-12-06/).

## Symptom

V9XD9 makes an 8 x 8 A8R8G8B8 texture of four levels in `D3DPOOL_MANAGED`,
fills level k with red k x 40h, and samples it with point filtering and
`MIPFILTER` point. `texldl` at level 2 reads red 0: level 0.
`Sm3LodPixel0..3 = FFFFFF00` (yellow, red read 00, in blue).

## What the instrumented HALs showed

All runs under a measurement HAL claiming PS 3.0 (not in the tree), with
extra logging in each:

1. **The mip filter arrives.** Stage 0's `MIPFILTER` is 1 (point); the
   folded minification filter is 3 (`V9XPS-instrumented-mip-walk.TXT`).
2. **The engine's mip walk never ran.** `mip_chain_checks` stayed 0 for
   the whole boot. The walk runs only for a top level with
   `DDSCAPS_MIPMAP`.
3. **The top level has neither the caps nor attachments.** ddsCaps
   `10005000h` (texture, video memory, local), dwFlags `2000h`, 8 x 8,
   `lpAttachList` 0 (`V9XPS-instrumented-texture-surface.TXT`).
4. **Only the top was created in video memory.** The last texture
   CreateSurface before the draw had `dwSCnt` 1, caps `5000h`, 8 x 8,
   and `texture_placed` rose by one for the whole texture
   (`V9XPS-instrumented-texture-create.TXT`).

## Hypotheses killed

- **The draw-time walk misses a chain DirectX 9 hands over whole.** Tried:
  CreateSurface remembered each multi-level placement by its top's
  offset, and resolve read the count back (the cubes' pattern). The row
  still read level 0 (`V9XD9-chain-registry-attempt.TXT`), and item 4
  shows why: no multi-level CreateSurface happens. Reverted, not
  committed.
- **The mip filter does not reach the sampler.** Item 1.

## Open

Why the runtime's texture manager puts one level in video memory. The
measurement caps claim `D3DPTEXTURECAPS_MIPMAP` in the DX9 caps. Not yet
looked at: the DirectX 7-era `dpcTriCaps` the engine reports, the
managed-resource path's own rules (the driver does not claim
`D3DCAPS2_CANMANAGERESOURCE`), and whether the lower levels are created
in system memory or not at all. If the runtime does this for every
managed texture, mipmapped DirectX 8 and 9 titles on this family sample
their top level only, under the clean HAL too; not checked with a
title.

## Effect on slice 5d

`texldl` and `texldd` are lowered and held to the interpreter on the host,
and their GCN 1 encodings pass the conversion; on the card they are
unproved until this is understood. The row's derivatives and `v0[aL]`
checks pass before it reaches `texldl`.

## 2026-12-07: the runtime asks for one level, whatever the pool

Five more instrumented runs on the 4570, each a measurement HAL that
logged every CreateSurface and CreateSurfaceEx (scratch builds, not in
the tree). Evidence beside the first runs, files dated 2026-12-07.

- **The texture has four levels at the API.** `GetLevelCount` returns 4
  (`Sm3LodLevels`, now a permanent line of the row).
- **Its system-memory copy is a full chain.** CreateSurfaceEx sees the
  8 x 8 top (handle 0Bh, caps 401808h: MIPMAP, COMPLEX, TEXTURE,
  SYSTEMMEMORY, with an attachment list), then its 4 x 4, 2 x 2 and 1 x 1
  as handles 09h, 0Ah, 08h (caps 401808h, DDSCAPS2_MIPMAPSUBLEVEL).
  System-memory surfaces never reach the driver's CreateSurface.
- **The video-memory copy is one surface.** The driver's only
  CreateSurface between them is `dwSCnt` 1, caps 5000h, DDSCAPS2
  400000h (NOTUSERLOCKABLE), 8 x 8, handled; CreateSurfaceEx names it
  0Ch. No 4 x 4, 2 x 2 or 1 x 1 video-memory surface is created at any
  point of the run: all 28 CreateSurface calls have `dwSCnt` 1.
- **A `D3DPOOL_DEFAULT` four-level texture is the same**: one 8 x 8
  CreateSurface (a temporary probe change, removed).

Killed:

- **The caps.** `GetDeviceCaps` returns `TextureCaps` 3EC45h
  (D3DPTEXTURECAPS_MIPMAP set, POW2 clear) and `TextureFilterCaps`
  03030700h (MIPFPOINT, MIPFLINEAR). The engine's DirectX 7 filter caps
  carry MIPNEAREST to LINEARMIPLINEAR. DirectDraw's surface caps include
  MIPMAP and COMPLEX (`ddhal_core.c`); `dd16.c` narrows them only for an
  engine without Direct3D. The minimum texture edge is 1. No D3DFORMAT_OP
  concerns mipmaps (`ddrawint.h`).
- **Bind-time sampler state.** The row now sets MIPFILTER before
  SetTexture; no change.

Open: what in the DirectX 9 runtime (`d3d9.dll` on Windows 98) sets the
video-memory level count to 1. The next step is reading that decision in
the runtime itself, which the measurements so far cannot reach. Until
then texldl and texldd are unproved on the card, and any mipmapped
DirectX 9 texture on this driver is likely drawn from its top level
alone.

## 2026-12-07 (later): DDI 9, not the caps

The same managed four-level 8 x 8 texture, made and preloaded
(`IDirect3DResource9::PreLoad`) by a temporary V9XD9 line, under a HAL
that logged every CreateSurface and claimed no PS 3.0, once at DDI 9 and
once at DDI 8 (`V9XD9.EXE=8` in `[Velocity9x.Direct3DDdi]`, the guest's
SYSTEM.INI restored after and its hash matched):

- **DDI 8**: one CreateSurface of four, `dwSCnt` 4, top caps 405008h
  (MIPMAP, COMPLEX, TEXTURE, VIDEOMEMORY), the 4 x 4, 2 x 2 and 1 x 1 at
  caps 405008h with DDSCAPS2 410000h (MIPMAPSUBLEVEL, NOTUSERLOCKABLE);
  handled; CreateSurfaceEx then sees the top with an attachment list.
- **DDI 9**: no CreateSurface with `dwSCnt` above 1 in the whole run.
- **The caps are the same at both**: `TextureCaps` 34805h (MIPMAP set),
  `TextureFilterCaps` 03030300h. GetLevelCount 4 at both.

So the runtime decides by the DDI level the driver answers, not by caps.
The PS 3.0 claim needs DDI 9, so DDI 8 is no way round it.

Reading `d3d9.dll` (DirectX 9.0c, 9 July 2004, 1,660,928 bytes, image
base 400000h) found: DirectDraw reached through `DdEntryN` imports, each
behind a jump stub (0045A63E-0045A69E, 00553164-005531F4);
`CheckDeviceFormat` reading TextureCaps at 3Ch of its D3DCAPS9 copy
(00428950); the format list fixed up at device creation (0042B7xx,
OFFSCREENPLAIN added for formats 15h-19h). The texture creation path and
its DDI 9 branch are not found yet. A web search for what a DDI 9 driver
must do for the runtime to create video-memory mip levels found nothing
that settles it.

## 2026-12-07: resolved, DirectX 9 lightweight mip-maps

`d3d9.dll` makes a texture lightweight when its levels are the whole
chain, its pool is not system memory or scratch, its usage is not a
target, depth or dynamic, and (by a device field, consistent with the
DDI level) the driver is at DDI 9. The top alone is created, marked
`DDSCAPS3_LIGHTWEIGHTMIPMAP`; the driver places the levels and TEXBLT
fills them. Windows 98's DirectDraw passes no level count (all zero),
so the driver takes the whole chain. The GCN engine now does both, and
V9XD9 `Sm3LodDeriv` passes on the card under the measurement claim.
Decision: [`2026-12-07-ddi9-lightweight-mipmaps.md`](../decisions/2026-12-07-ddi9-lightweight-mipmaps.md).
