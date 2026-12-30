# GMA 950: the small mip levels of a DXT cube map come out wrong

Date: 2026-12-29

Status: open, cause not looked for. No program is known to show it.

V9XD32's T19 has a DxtMips row since `6e7c01924` (2026-12-28): whole mip chains of
flat textures and every level of a 16x16 cube, in DXT1, DXT3 and DXT5. The flat
chains pass on the netbook (GMA 950, `8086:27AE`). The cube fails in all three
formats, with the same mask, `00051F3F`; the first wrong pixel is `00180CFF`
where `00180C08` was asked for.

It is not from 1.13.1: released 1.13.0 (`15281c5e8`) fails with the same mask on the
same PC. Whether anything before 1.13.0 passed is unknown, since the row is newer.

The release checks had not run it there. The netbook's list has `/ddi6` and `/ddi5`,
and T19 is skipped at both (no pixel shaders). The run after the probes, new in
1.13.1's checks, is the first at the default level.

Not known: whether the other Gen3 chips do the same, and whether the levels are laid
out wrong or read wrong.

Evidence: [1.13.1](../probe/1.13.1-release-checks-2026-12-29/gma950/) (the
`after-probes` report) and [1.13.0](../probe/1.13.1-ab-2026-12-29/gma950-1130/).

## 2026-12-30: seen by dispbench, and causes by reading

dispbench 9006a01 on the same netbook, driver 1.14.0 unreleased (CRC32 `ECDF87D4`),
DirectX 9 at 16 bits, run `20261230-145557` of its
`docs/results/w9qi2be2-gma950-v9x`:

- **Every face and level of a DXT cube is wrong,** not only the small ones: 48 of 48
  cases in DXT1, DXT3 and DXT5. The mask above says so too: `1F3F` is all five levels
  and all six faces.
- **Flat DXT chains are wrong as well.** Every level but the first is drawn as the
  first, 41 cases. This record says they pass, but the 1.13.1 report it cites has
  `T19DxtMips1Ps64x64=0007007E`: seven levels, the last six wrong.

Causes, by reading at `04ff996f4`:

- Flat: `v9x_d3d_i9xx_bind_texture` samples DXT at "level 0 alone", known and written
  down in the [decision](../decisions/2026-12-07-gen3-dxt.md); trees for DXT were left
  for a later step. The caps claim mipmaps for every format, so a program is not told.
- Cubes: `create_surface` sends DXT to `v9x_d3d_i9xx_create_dxt` before it looks for a
  cube. So a DXT cube is never entered among the placed cubes, `v9x_d3d_i9xx_shader_unit`
  does not find it, and it is bound as a flat map of the +X face.

Unlike the flat chains, which are only sharper and shimmer, a DXT cube is a wrong
picture.
