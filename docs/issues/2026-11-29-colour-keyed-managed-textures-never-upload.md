# Colour-keyed managed textures never reach video memory (Croc draws untextured)

Date: 2026-11-29. Reporter: vico (VOGONS t=112189), Radeon 9200 SE on
Windows 95, Croc: Legend of the Gobbos (`CROCD3D.EXE`) with every texture
missing. Reproduced in-house on the netbook (GMA 950, Windows 98 SE,
DirectX 9 runtime, intel-gma from `win95-minivdd`, boot 379), so it is not
the card, the family or Windows 95. Status: fixed on branch
`colour-key-blits` and measured on the netbook only
([decision](../decisions/2026-11-29-source-colour-keyed-blits.md));
merged to main as `3a66085b` on 2026-11-29 without other machines' release
checks; not run on vico's card.

## What is seen

Croc's title and levels draw with vertex lighting and no textures
([netbook frame](../probe/croc-managed-colour-key-netbook-2026-11-29/croc-title-untextured-gma950.png),
vico's in [his files](../probe/vico-rv280-win95-croc-2026-11-29/)). The
driver's snapshot on both machines: thousands of draws with texture
coordinates and no texture handle (`DrawsNoHandle`, `NoHandleWithUv`),
`TextureHandleLast=0`, and no texture surface ever created through the
HAL (`TexturePlaced` and `CountCreateSurface` unchanged).

## How it was found

A logging `ddraw.dll` proxy in Croc's folder
([source](../probe/croc-managed-colour-key-netbook-2026-11-29/ddproxy.c)).
Windows 9x matches a loaded DLL by name system-wide, so the proxy is
`DDPRX.DLL` and a copy of the game has its `LoadLibrary("ddraw")` string
patched to load it. It wraps IDirectDraw/2/4, IDirect3D/2/3 and
IDirect3DDevice3, and hooks the game's `CreateFileA`, `ExitProcess` and
unhandled exceptions. Croc is DirectX 6 (`DirectDrawEnumerateExA`,
`IDirectDraw4`, `IDirect3D3`, HAL device), and every call it makes
succeeds ([log](../probe/croc-managed-colour-key-netbook-2026-11-29/DDPROXY-croc-first3000.LOG)).
Its textures are `DDSCAPS_TEXTURE` with `DDSCAPS2_TEXTUREMANAGE`, 565 and
4444, which the runtime keeps in system memory and copies to video memory
when drawn with.

`MTEX` ([source](../probe/croc-managed-colour-key-netbook-2026-11-29/mtex.c),
[results](../probe/croc-managed-colour-key-netbook-2026-11-29/MTEX.TXT))
then varied one thing at a time on the same device, reading the driver's
counters before and after each run. Managed textures upload (one HAL
CreateSurface and one `TexturePlaced` per texture, real handles) with:
one or 700 textures, 1x1 to 64x64, 565 or 4444, DrawPrimitive or
DrawIndexedPrimitive with Croc's flags `0x1C`, Z on, Croc's stage-0
states, filled by Lock, five scenes, textures made before the device,
and a second DirectDraw object kept alive as Croc keeps one. They do not
upload with **a source colour key** (`SetColorKey(DDCKEY_SRCBLT)`) and
`COLORKEYENABLE`, Croc's render state `0x29`=1: zero textures placed,
draws arrive without a handle, as in Croc.

A colour-keyed texture created straight into video memory
(`DDSD_CKSRCBLT`, `DDSCAPS_VIDEOMEMORY`) returns `0x887600DC`,
`DDERR_NOCOLORKEYHW`; the same texture without the key succeeds.

## Cause

The driver reports no colour-key support to DirectDraw: `dwCKeyCaps` is
0 and `DDCAPS_COLORKEY` is not in `dwCaps` (the HAL caps Croc read:
`dwCaps=14000441`, `dwCKeyCaps=0`). DirectDraw therefore refuses any
video-memory surface with a source colour key, and the runtime's
video-memory copy of a keyed managed texture fails silently. The Direct3D
side already honours texture colour keys (`V9xHalSetColorKey`,
`v9x_d3d_color_key_*`); only the DirectDraw caps say otherwise. Every
family is affected.

## Why the fix is not one bit

`DDCAPS_BLT` is advertised, so a blit the driver declines reaches the
application as `DDERR_UNSUPPORTED` rather than being emulated
(`ddhal_core.c`, the depth and colour-fill comments). Today a
source-keyed 2D blit works because, with no key caps, DirectDraw does it
in the HEL. Advertising `DDCKEYCAPS_SRCBLT` hands those blits to
`V9xHalBlt`, which has no key path, and would break colour-keyed sprite
blits in other games. The fix needs a source-keyed copy (`DDBLT_KEYSRC`,
and `DDBLT_KEYSRCOVERRIDE`) in the driver first, at least on the CPU in
`blt_cpu.c` for every depth, with a host test, then the caps.

## Also found

- Croc divides by zero (`div ecx` at `0043444D`, CRT exit `C0000094`)
  when the CD has one track: its music-track picker wraps with
  `% (tracks - 1)`. A data-only test image needs audio tracks. Not ours.
- The netbook's SYSTEM `V9XTRACE.EXE` is the 1.0-era build and reads
  `abi-mismatch` against this build; the matching tool was run as
  `C:\V9XDIAG\V9XTRCW.EXE`.
