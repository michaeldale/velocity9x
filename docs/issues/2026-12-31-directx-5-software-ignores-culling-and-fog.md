# Software Direct3D through DirectX 5: culling, fog, specular and mipmaps have no effect

Date: 2026-12-31. Measured on the 86Box guest `Win98SE-Fast-D3D-Glide` (emulated Voodoo3
3500, 533 MHz), Windows 98 SE with no DirectX 7, `vbe` package, version 1.14
(`V9XHAL.DLL` CRC32 `A8B2FF77`), 640x480 at 16 bits, dispbench 05e7114.

Status: open. Cause not looked into. **The guest's build is not known to be current,
so run it on `main` first.** Specular on this path was
[fixed on 2026-12-30](2026-12-29-software-d3d-claims-specular-and-drops-it.md), and may
be all that is needed for that row.

## Measured

dispbench's DB3D through DirectX 5, the HAL device. 21 checks fail and no call does:

| Check | Seen |
|---|---|
| `Cull.*.Tl.Cw`, `.Ccw`: list, indexed, strip, fan, execute buffer | both windings are drawn, whatever the cull mode |
| `Cube.Inside.Ccw`, `BatchCost.Culled` | the same |
| `FillFog`, factor 80h | the quad's plain colour, CE3D19 for 641E8E |
| `FillSpecular`, 3C3C3C, and `Draw.FlatIndexed.Specular.Fixed` | the plain colour, CE3D19 for FF785A |
| `FillTexMipNearest`, `FillTexMipLinear` | another level's colour than the one due |

The same package passes all of its DirectX 7 checks on the RTX 3080 (M-Y594FB, CRC32
`80210638`) and on the HD 5450 in W9QI0DAD (`5DB91672`). So it is DirectX 5's path, or
this older build.

What the device claims was not compared: a cap it does not claim would make its row
the program's business.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId vm-w98se-fast-d3d-v9x -Environment 86box -Port 9885 -Tools DB3D -Db3dInterface dx5 -Db3dDepths 16
```

It takes six minutes there. On a machine with DirectX 7 the same command asks for
DirectX 5's interface.

Evidence: dispbench `docs/results/vm-w98se-fast-d3d-v9x`, run `20261231-151358`.

## 2027-01-01: the comparison with the RTX 3080 and the HD 5450 does not hold

Both draw in hardware with the `vbe` package: plain fills of 24,000 and 675 million pixels a second
in the same runs, and OpenGL names the HD 5450 there. So their passes say nothing about the software
renderer, through DirectX 5 or 7. Nothing measured here tells the two apart: the software renderer
has to be run through DirectX 7 too, on a machine that has it.
