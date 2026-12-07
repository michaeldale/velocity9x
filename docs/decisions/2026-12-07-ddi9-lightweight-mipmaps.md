# DDI 9 lightweight mip chains: the driver places the levels

Date: 2026-12-07. Machine: the i5-4570 with the R7 250 (Oland), Windows 98
SE, DirectX 9.0c (`d3d9.dll` of 9 July 2004, 1,660,928 bytes). Plan:
[`directx9c-shader-model-3.md`](../plans/directx9c-shader-model-3.md),
slice 5d's owed card proof. Resolves
[`2026-12-06-ddi9-managed-texture-one-level-in-vidmem.md`](../issues/2026-12-06-ddi9-managed-texture-one-level-in-vidmem.md).
Evidence: [`docs/probe/ps30-lod-deriv-oland-2026-12-06/`](../probe/ps30-lod-deriv-oland-2026-12-06/),
files `*-lightweight-*-2026-12-07.TXT`.

## What the runtime does

Read in `d3d9.dll`, decompiled with Ghidra (headless, every function to
text) beside a `dumpbin` disassembly:

- `IDirect3DDevice9::CreateTexture` is entry 23 of the device vtable at
  00416FF0 (0048A5F0). It calls 0049AFE0, which builds the texture.
- 0049AFE0 asks 004A0270 whether the texture is to be lightweight. When
  it is, the object is made with one driver surface where it would
  otherwise have one per level.
- 004A0270 answers yes only when all of these hold: the requested levels
  equal the whole chain to 1 x 1 (00499550's count of the longer edge's
  bits); the pool is not SYSTEMMEM or SCRATCH; the usage has none of
  RENDERTARGET, DEPTHSTENCIL, DYNAMIC (and one more bit, 400000h); a
  device field at +28h is above 7; the device type is not REF or SW; the
  format passes a further test (004280B0, not traced). A MANAGED texture
  also needs a bit of the driver's description (004900C0, bit 28 at
  +14Ch), unless a flag at +40h is set.
- At DDI 8 the same texture is created as a full chain (measured
  2026-12-07, the issue's last section), so the +28h field stays at or
  below 7 there. That it is the DDI level is consistent with both runs;
  where it is set was not traced.

This is DirectX 9's lightweight mip-map (Microsoft Learn, "Handling
Lightweight MIP Map Textures"): the levels below the top have no
surfaces; a video-memory one is placed by the driver, never locked or
named by another DDI, and filled by `D3DDP2OP_TEXBLT`.

## Measured (scratch builds, not in the tree)

Measurement HALs claiming PS 3.0 (the SWVP measurement's caps), with
extra log lines:

1. **The top says it is lightweight.** The texture's one CreateSurface:
   DDSCAPS2 400000h (NOTUSERLOCKABLE), **DDSCAPS3 400h
   (LIGHTWEIGHTMIPMAP)**, ddsCaps 5000h, 8 x 8.
2. **No level count reaches the driver.** `dwMipMapCount` in
   DDRAWI_DDRAWSURFACE_MORE is 0; the surface description's flags are
   1007h (no DDSD_MIPMAPCOUNT) and its count 0; no other DWORD of the
   description, the MORE structure or the local surface holds 4
   (`V9XPS-lightweight-create-dump-2026-12-07.TXT`). Killed: the
   hypothesis that Windows 98's DirectDraw carries
   `DD_SURFACE_MORE.dwMipMapCount` as Windows XP's does. The count is
   still known: by 004A0270's first condition it is the whole chain.
3. **TEXBLT arrives** (op 26h, 38 of them in the run); its destination is
   the lightweight top, its source the system-memory copy, a full chain
   with attachments (as measured on 2026-12-07).
4. **With the fix, texldl and texldd read the right levels.** V9XD9
   `Sm3LodDeriv` PASS, all four points green; every SM3 row and the run
   PASS under the claim (`V9XD9-lightweight-fix-2026-12-07.TXT`). TEXBLT
   filled levels 1-3 at the layout's places: 4 x 4 at +200h pitch 40h,
   2 x 2 at +300h pitch 80h, 1 x 1 at +400h pitch 100h
   (`V9XD7-lightweight-fix-2026-12-07.TXT`).

## What changed

- `win9x_ddraw_abi.h`: DDSCAPS3 at 38h and `dwMipMapCount` at 18h of
  DDRAWI_DDRAWSURFACE_MORE, and `DDSCAPS3_LIGHTWEIGHTMIPMAP`.
- `d3d_vi.c` `create_surface`: a lightweight top of a linear format is
  placed with room for the whole chain, in `v9x_d3d_vi_chain_layout`'s
  order, and remembered by its offset with its level count (a nonzero
  `dwMipMapCount` smaller than the chain is taken if a runtime sends
  one). The record is 1024 slots hashed by offset, a lookup at most eight
  compares, freed when the top is destroyed. A top with no free slot in
  its window keeps its room and samples level 0, as before.
- `d3d_vi.c` resolve: a texture at a recorded offset samples that many
  levels.
- `V9X_D3D_ENGINE_OPS.texture_level`, APPENDED (a new member of the
  internal engine table, no new exported symbol): a lightweight chain's
  level as address, pitch and edges. The GCN engine answers it.
- `d3d_core.c` TEXBLT: below the destination's last surface it asks the
  engine for the level, and copies the source level there. Every other
  case runs as before.

## Not covered

- DXT lightweight chains: placed as their top alone and sampled at level
  0, as before. Their levels are 1D-thin tiles, which TEXBLT's linear
  copy cannot fill.
- A lightweight system-memory source (one surface holding the chain in
  the runtime's own layout). The source measured here was a full chain;
  a lightweight one would fill the top only.
- Lightweight cubes and volumes: not seen; cubes still arrive whole.
- The clean HAL (PS 2.0) with a mipmapped DirectX 9 title: the change
  runs for any DDI 9 process, but only V9XD9's rows were run.
- DDI 8 after the TEXBLT change: the path for a destination with
  surfaces is unchanged in logic; not rerun on the card with V9XD32.

## State left

The 4570 runs a HAL built from this tree with no measurement code: PS
2.0 claimed, hash matched. V9XD9 passes there, the SM3 rows skipped
(`V9XD9-clean-after-lightweight-2026-12-07.TXT`).
