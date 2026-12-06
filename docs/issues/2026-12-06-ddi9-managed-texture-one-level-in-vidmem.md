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
