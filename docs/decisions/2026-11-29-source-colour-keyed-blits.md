# Source colour-keyed blits, and the colour-key caps that need them

Date: 2026-11-29. Branch `colour-key-blits`, build `804d0a17-dirty` (the
branch's code before its commit). Machine: the netbook, GMA 950, Windows
98 SE, intel-gma, boot 380.

## Why

The driver reported no colour-key support to DirectDraw (`dwCKeyCaps` 0,
no `DDCAPS_COLORKEY`), so DirectDraw refused every video-memory surface
with a source colour key (`DDERR_NOCOLORKEYHW`), and the runtime's copy of
a keyed DirectX 6 managed texture failed silently. Croc drew untextured on
every family
([issue](../issues/2026-11-29-colour-keyed-managed-textures-never-upload.md)).

The cap could not simply be set. `DDCAPS_BLT` is advertised, so a blit
`V9xHalBlt` declines reaches the application as `DDERR_UNSUPPORTED`, not
the HEL; with `DDCKEYCAPS_SRCBLT` claimed, every source-keyed 2D blit
comes to the driver, which had no key path.

## What changed

- `src/common/blt_key.c`: the keyed pixel loop, 1 to 4 bytes per pixel,
  the key masked to the depth, overlapping copies walked in the safe
  order. Host-tested in `tests/host/test_blt_key.c`, seen failing (19
  checks against a stub) before the loop was written.
- `v9x_srccopy_body` takes `DDBLT_KEYSRC` (the source surface's key, the
  measured LCL field) and `DDBLT_KEYSRCOVERRIDE` (`bltFX`), and sends a
  keyed blit to the CPU on every family through `v9x_cpu_copy_keyed_in`,
  with the screen-shadow path as the plain copy has it. No engine is
  asked to key.
- Caps: `DDCAPS_COLORKEY` and `DDCKEYCAPS_SRCBLT`, in `DriverInit` and in
  `dd16.c`'s caps for a chip without Direct3D. Not claimed: destination
  keys, key ranges (`SRCBLTCLRSPACE`), stretching, so DirectDraw keeps
  emulating those and never sends them here.

## Measured on the netbook

| Check | Before (boot 379) | After (boot 380) |
|---|---|---|
| HAL caps | `dwCaps=14000441`, `dwCKeyCaps=0` | `dwCaps=14400441`, `dwCKeyCaps=00000200` |
| CKBLT: `Blt KEYSRC`, `KEYSRCOVERRIDE`, `BltFast SRCCOLORKEY`, plain, overlapping keyed | 5 of 5 pass (DirectDraw's emulation) | 5 of 5 pass (the driver), pixel-exact |
| Keyed texture created in video memory | `887600DC` `DDERR_NOCOLORKEYHW` | `00000000` |
| MTEX `/n:20 /s:32 /ck` (managed, keyed) | 0 placed, draws without a handle | 20 of 20 placed, none without a handle |
| Release-check probes (`run-release-checks -Machine gma950`) | - | 7 of 7, no verdict changed from 1.1.0 |
| Croc (`CROCD3D.EXE`, Direct3D, 640x480x16) | every surface untextured | textured: floor, lava, Croc, crystals ([frame](../probe/colour-key-blits-2026-11-29/croc-textured-gma950-boot380.png)) |

Evidence in [colour-key-blits-2026-11-29](../probe/colour-key-blits-2026-11-29/):
CKBLT before and after, MTEX after, the release-check folder, the
snapshot from the Croc run (`TexturePlaced=252`).

## What the evidence does not show

- On the GMA 950 the keyed parts of Croc's textures (the logo, the
  crystal) draw their key colour as black boxes. That is
  [Gen3 never honouring texture colour keys](../issues/2026-10-15-gen3-draws-the-colour-key.md),
  open since 2026-10-15, not this change. Families that read
  `HASCKEYSRCBLT` from the surface (RV280 among them, `d3d_rv280.c`)
  should key; not seen on any.
- Only the GMA 950 ran this build. The caps change touches every family:
  every source-keyed 2D blit now runs on the CPU in the driver where
  DirectDraw's HEL did it before. No other machine, game or speed was
  checked.
- vico's Radeon 9200 SE on Windows 95 has not run it.
