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
