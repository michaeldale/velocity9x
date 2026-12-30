# Wireframe and point fill are drawn solid

Date: 2026-12-30. Measured on the GMA 950 netbook (W9QI2BE2), Windows 98 SE,
boot 547, driver 1.14.0 unreleased (`V9XHAL.DLL` CRC32 `ECDF87D4`), 640x480 at
16 bits, dispbench f1995ee.

Status: open. Cause by reading at `04ff996f4`. No fix tried.

## Measured

Triangles with `D3DRENDERSTATE_FILLMODE` at POINT and at WIREFRAME are drawn solid:
4 of 4 cases through DirectX 7 and 4 of 4 through DirectX 9.

## Cause

Nothing reads the state. The only mention of it under `src/display32` is the SVGA
engine's, which sets its host to solid. So every engine ignores it, by reading; only
the GMA 950 was measured.

The core has what is needed: a triangle's edges as lines and its corners as points,
through the sinks that draw lines and points now. Those have a fault of their own,
[a pixel off](2026-12-30-lines-and-points-a-pixel-off.md).

No game is known to show it. Editors and debugging views use wireframe.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId w9qi2be2-gma950-v9x -Environment metal -EndpointHost <guest> -Tools DB3D,DB3D8 -Db3dDepths 16 -Cases cases\C6.DBC
```

Fixed means no `fill=solid`.

Evidence: dispbench `docs/results/w9qi2be2-gma950-v9x`, run `20261230-153110`, the `.JNL`
files.
