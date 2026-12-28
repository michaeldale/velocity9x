# Glide drew nothing on every engine without a 32-bit depth buffer

**Status: fixed, and measured on QEMU's CPU engine. Never released: it came in
with PR 93 (`aaf52863f`) after 1.12.0. Found by the 1.13.0 release checks.**

Machine: QEMU 11 `-vga std` (`1234:1111`), Windows 98 SE, `vm` package
`358507228`, boot 55.

## What was seen

V9XGLIDP, which passed on 1.12.0, failed 13 of its rows. Clears and flips were
right; every triangle, line and texture was missing. `V9XGLIDE.LOG`:

```
device: depth 640x480 bits=32
draw refused: result=1 triangles=2 storage/format=0000
census   draws: drawn=0 refused=29 culled=0 skipped-textured=0
```

## Cause

`aaf52863f` made Glide ask DirectDraw for a 32-bit depth surface first and take
16 bits only when that failed. DirectDraw makes the 32-bit surface whether or
not the engine takes one: `V9xHalCanCreateSurface` judges stencil formats only,
on purpose. An engine whose limits have `depth32_bits` 0 then refuses the
surface at each draw.

By reading, that is every engine with 16-bit depth only: the CPU engine, the
ViRGE, Mach64, Rage II, Rage 128, Radeon 9200/9250, Radeon X1200 and X1300,
R6xx/R7xx, SiS 6326, RIVA 128 and Mystique. Only the CPU engine was measured
failing. The HD 4600, GMA 950, R7E, HD 5450, HD 7570 and VMware pass on the
same build; the merge checks ran none of the 16-bit engines.

## Fix

The render interface's describe already states `depth32_bits`, and the OpenGL
driver reads it. Glide now describes the engine before it makes the depth
surface, and asks for 32 bits only when that field is not zero. `GLIDE2X.DLL`
and `GLIDE3X.DLL` share the file.

With the fixed `GLIDE2X.DLL` beside the test program on the same guest:
`depth 640x480 bits=16`, 29 of 29 draws drawn, V9XGLIDP `failures=0`.
