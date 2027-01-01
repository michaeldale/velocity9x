# RTX 3080: a texture without mipmaps is drawn 24 to 48 times slower than one with them

Date: 2027-01-01. Measured on M-Y594FB (Xeon W3680), 1.14.0, Windows 98 SE, desktop
1920x1080x32, on 2026-12-31 by dispbench (`05e7114`) at 640x480 at 16 bits. One run.

Status: a fix is written, on branch `ga102-one-level`, and has not run on any card. Cause by
reading, still not confirmed.

## Measured

Millions of pixels a second through DirectX 7; DirectX 9 is the same. The HD 5450 is the one in
W9QI0DAD, the same test.

| Fill | RTX 3080 | HD 5450 |
|---|---:|---:|
| Plain | 24,116 | 675 |
| 256x256, 16-bit, point | 580 | 673 |
| 256x256, 16-bit, bilinear | 287 | 671 |
| 256x256, 32-bit, bilinear | **153** | 670 |
| 256x256, 16-bit, bilinear, full mip chain | 13,853 | 673 |
| 32x32, one level | 2,797 | 673 |
| 128x128, one level | 815 | 673 |
| 512x512, one level | 138 | 671 |
| 1024x1024, one level | 83 | 365 |
| Two textures | 126 | 330 |

It falls as the texture grows, and the mip chain's speed shows the card can do it. The pictures
are right.

## By reading, at `815e59590`

`d3d_ga102.c` copies a mip chain into tiles in the card's own memory (`v9x_d3d_ga102_mip_copy`).
A texture with no such copy is sampled where DirectDraw put it (`V9X_GA102_VM_WINDOW`), in
rows. And every mode but the one Windows started in
[draws in a block of system memory](../decisions/2026-12-28-ga102-hitman-memory.md), as this test
did. So each texel would come over the bus. At least where DirectX 9 makes a light-weight chain, one of
fewer than two levels is given no copy. Not checked: the same for DirectX 7, and how fast it is in the
mode Windows started in.

## The fix, not run

- A texture of one level gets a tiled copy in the card's memory at the first draw that samples it,
  for every DirectX version, and the copy is renewed after a write, as a mip chain's is.
- Textures made with mipmaps but drawn without a mip filter were read from the surface too, though
  they had a copy. They now read the copy (host test, failed before).
- The pool holds 94 MiB and 1,024 textures. A one-level copy is dropped when a mipmapped, DXT, cube
  or volume texture finds no place; each time halves what such copies may hold. This part has no
  host test.
- A texture made as a render target is left as it was: its picture would cross the bus twice at
  each change. It stays slow.
- The GeForce GT 630 compiles the same source, so it changes there too.

To look for on the card, besides the speed: a texture written often, such as a film or a moving light
map, now has all of itself copied after each write; and pictures that show an old texture, which
would be a write the driver was not told of.

## What it may slow

Menus, text, sky boxes and light maps, which often have one level, in any full-screen mode that is
not the desktop's. No game was measured for it.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId m-y594fb-rtx3080-v9x-vbe -Environment metal -Relay M-Y594FB -Tools DB3D -Db3dDepths 16
```

Fixed means `FillTexSize.256` near `FillTexMipNearest`.

Evidence: dispbench `docs/results/m-y594fb-rtx3080-v9x-vbe`, run `20261231-150101`.
