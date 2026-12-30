# GMA 950: two small faults of cube maps, causes unknown

Date: 2026-12-30. Measured on the GMA 950 netbook (W9QI2BE2), Windows 98 SE,
boot 547, driver 1.14.0 unreleased (`V9XHAL.DLL` CRC32 `ECDF87D4`), 640x480 at
16 bits, dispbench 9006a01.

Status: open, an open question. Neither cause was looked for beyond what is said here.

## Measured

1. **DirectX 7: a cube of 256x256 whose level the card chooses is mixed with the
   next level,** by about 6 parts in 100, though the mip filter is POINT. 9 of 9
   cases, in A8R8G8B8, X8R8G8B8 and R5G6B5, three faces each. The same in
   A1R5G5B5 and A4R4G4B4 is right, and so are all of them through DirectX 9.
2. **Two faces of an A4R4G4B4 cube, +Z and -Z, are wrong among other textures and
   right when drawn alone,** through DirectX 7 and through DirectX 9, in every run.
   With only the A4R4G4B4 cubes in the frame they are right too, so something
   drawn before them matters.

The error in the first is small enough that no one would see it in a game. The
second is a wrong picture; no game is known to show it.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId w9qi2be2-gma950-v9x -Environment metal -EndpointHost <guest> -Tools DB3D,DB3D8 -Db3dDepths 16 -Cases cases\C5.DBC
```

Evidence: dispbench `docs/results/w9qi2be2-gma950-v9x`, run `20261230-145557`, the `.JNL`
files.
