# DirectX 8 "not available" when a program opens DirectDraw before D3D8.DLL

Date: 2026-12-10

Status: open. Reproduced on the X1300; cause confirmed by one switch.
GitHub issue 28 (Ironlake mobile, 1.3.0).

## Report

The owner of an Ironlake mobile (`8086:0046`) on 1.3.0: 3DMark 2001 SE
(build 330, DirectX 9.0c) offers no hardware renderer at 32 or 16 bpp.
dxdiag's Display tab shows **DDI Version: 5** and the note "Hardware
accelerated Direct3D 8+ is not available because the display driver does
not support it", and only its DirectX 7 test runs. His trace
(V9XDIAG-1.3.0.zip, build 98d7ac50) shows `Dp2Callbacks3Served=10`: the
driver did hand out the DirectX 6 interface (DDI 6) to some objects.

## Reproduced on the X1300

M-5CAPM3 (Radeon X1300 RV515, released 1.5.0, 800x600x16, boot 81),
`DXDIAG.EXE /t`
([`../probe/gh28-ddi-x1300-2026-12-10/`](../probe/gh28-ddi-x1300-2026-12-10/)):

- `dxdiag-run1.txt`: DDI Version 5, and the same "Hardware-accelerated
  Direct3D 8 is not available" note.
- `dxdiag-ddi6.txt`: with `[Velocity9x.Direct3DDdi] DXDIAG.EXE=6` added to
  SYSTEM.INI, DDI Version 6 and no such note. SYSTEM.INI was restored
  afterwards (hash-checked).

On the same machine V9XD32 gets a Direct3D 8 HAL device and its caps
(`T17D3D8HalCapsHr=0`, 1.5.0 release checks), so the X1300's DDI 6 path
is not what fails.

## Cause

`v9x_d3d_dp2_for_process` (`src/display32/d3d/d3d_core.c`) gives an
engine with one texture stage, no T&L, no pixel shaders and no DXT
DDI 6 only when the process has `D3D8.DLL` loaded at the moment its
DirectDraw driver object is made, and DDI 5 otherwise. The level is
latched for that object (`v9x_d3d_object_ddi6`). dxdiag makes its
DirectDraw object before it loads `D3D8.DLL`, so it gets DDI 5, and when
it then asks Direct3D 8 for a device there is no DrawPrimitives2 to give
one. V9XD32 loads `D3D8.DLL` first and is not affected. 3DMark 2001 SE is
not yet measured, but fails the same way on the Ironlake.

Engines this applies to: every Direct3D engine with the DrawPrimitives2
policy bit, one texture stage and no DDI 8 (`V9X_DD_ENGINE_CAP_D3D_DDI8`)
- among them the X1300, the X1200, the Ironlake, the HD 2400/2600 and the
Evergreen and Cayman Radeons, whose README rows say "Direct3D 8: Not run".
Engines with two stages already give every program DDI 6.

## Not decided

Which programs should get DDI 6. Every program (as two-stage engines
already do) costs DX5-era programs the DrawPrimitives2 path's
per-triangle work; detecting a DirectX 8 program more reliably than "has
loaded D3D8.DLL" is the narrower route.
