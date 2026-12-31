# DirectX 9: one UpdateSurface of part of a texture, and the device draws nothing more

Date: 2026-12-30. Measured on the GMA 950 netbook (W9QI2BE2), Windows 98 SE,
boot 547, driver 1.14.0 unreleased (`V9XHAL.DLL` CRC32 `ECDF87D4`), 640x480 at
16 bits, dispbench 9006a01.

Status: open. That the driver does not draw the record is read at `04ff996f4`; why
the device stays broken was not traced. No fix tried.

## Measured

A texture in `D3DPOOL_DEFAULT` is filled by `UpdateTexture`, which is right. Then
`UpdateSurface` copies a rectangle from the middle of its system-memory twin.

- `UpdateSurface` answers `D3DERR_DRIVERINTERNALERROR` (88760827h).
- So do the calls after it, and nothing more is drawn until the program makes a new
  device: 10 of 10 cases, in A8R8G8B8, R5G6B5, A4R4G4B4, DXT1 and DXT5, 64x64 to
  512x512, with one level and with seven.
- A new device draws at once. The machine is not hurt.

The same upload by `UpdateTexture`, whole or by its dirty rectangle, by Lock, or
from the managed pool is right.

## Cause

`d3d_core.c` hands `V9X_DP2OP_SURFACEBLT` back to the runtime's parser, with
`COLORFILL` and `GENERATEMIPSUBLEVELS`: "UpdateSurface, ColorFill and mip
generation are not claimed (spec question 4)". There is no cap by which a program
could learn that: `UpdateSurface` is DirectX 9's only way to copy a rectangle into
a texture. By reading, every engine answers so.

Not tried: `ColorFill`, which goes the same way.

## Ways to fix it

`v9x_d3d_ddi9_blt_side` and `_copy` already copy rows for op 81. `SURFACEBLT`
could use them, with cells of a DXT block for DXT.

No game is known to show it. One that updates part of a texture would lose its
picture for good.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId w9qi2be2-gma950-v9x -Environment metal -EndpointHost <guest> -Tools DB3D8 -Db3dDepths 16 -Cases cases\C5.DBC
```

Fixed means no `hangs` with `upload=COPY-RECT`.

Evidence: dispbench `docs/results/w9qi2be2-gma950-v9x`, run `20261230-145557`, the `.JNL`
files.

## More cards, 2026-12-31

dispbench 05e7114, 640x480 at 16 bits, runs of 2026-12-31 under its `docs/results`.

| Card | DirectX 9, `upload=COPY-RECT` |
|---|---|
| VMware (`20261231-150253`) | 10 of 10 draw nothing more, as on the GMA 950 |
| t630 (`20261231-150536`) | 10 of 10; DB3D8 itself ended twice, at the first two cases |
| HD 4600 (`20261231-150400`) | DB3D8 ended at the first two cases, three times; the other 8 and what follows them were not reached |

So on the t630 and the HD 4600 it can end the program and not only its device. Where it
ended was not looked into: the PCs stayed up, and no fault address was kept.
