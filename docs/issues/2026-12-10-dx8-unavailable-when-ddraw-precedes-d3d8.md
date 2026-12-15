# DirectX 8 "not available" when a program opens DirectDraw before D3D8.DLL

Date: 2026-12-10

Status: fixed in source 2026-12-10 (every program gets DrawPrimitives2),
measured on the X1300; not yet run on an Ironlake or in 3DMark 2001 SE.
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

## Fix

Michael, 2026-12-10: DDI 6 for every program. `v9x_d3d_dp2_for_process`
now answers DrawPrimitives2 (DDI 6, or 7 on a T&L engine) for every
program not listed `=5` in `[Velocity9x.Direct3DDdi]`, on every engine
that serves it; the two-stage and `Direct3DDdi=6` cases it replaces gave
the same answer. The cost is the DrawPrimitives2 path's per-triangle work
for DX5-era programs on single-stage engines (Half-Life lost 30 % on it
before the Clear2 fix, `2026-10-06-ddi6-runtime-call-rate.md`); a program
that suffers can be listed `=5`.

Measured on M-5CAPM3 with the uncommitted build's V9XHAL.DLL installed by
WININIT rename (boot 82, hash-checked), no SYSTEM.INI entry:

- `dxdiag-fixed.txt`: DDI Version 6, no Direct3D 8 note.
- `v9xd32-default.TXT`: Result PASS (T12 skipped, one stage; T24 skipped,
  no D24S8; T18 no T&L device; T19 no pixel shaders);
  `T17D3D8HalCapsHr=0`.

Then the committed `6010cfbd` packages on the three online single-stage
Radeons, by the release-check runner
([record](../decisions/2026-12-10-ddi6-for-all-checks.md)): X1300, HD 7570
and HD 4200, no probe verdict changed against 1.5.0; dxdiag DDI 6 on
the X1300 and HD 7570 (the HD 4200's dxdiag wrote no report); 3DMark
2000, now through DrawPrimitives2, completes with clean counters and
correct grabs (HD 7570 10771, HD 4200 1216 against 1267 at DDI 5).

Not run: 3DMark 2001 SE (not installed on these machines), any DX5-era
game, and any Ironlake.

## 2026-12-15: the Ironlake on 1.7.0 (GitHub issue 28)

Wraith1080's Acer Aspire 4740 (Ironlake mobile `8086:0046`, 1366x768x32)
on 1.7.0 5c7ea260. On 1.6.0 dxdiag already read DDI 6 and passed the
Direct3D 8 test. On 14 Dec he sent his whole `C:\V9XDIAG` and a
screenshot of 3DMark 2001 SE's Display and CPU Settings with the
pipeline list open:

- **Rendering Platform:** "Velocity9x Intel HD Graphics (Ironlake
  mobile)", which is this driver's HAL device.
- **Rendering Pipeline:** one entry, "D3D Software T&L".

That is the hardware device with transform and lighting on the CPU, which
is how 3DMark 2001 SE lists every engine here without hardware T&L. The
HD 4600, GMA 950, RV630, GT218 and Oland runs on record all used "D3D
software T&L". The report described this as "only software renderer",
which reads it as the reference rasteriser. It is not.

The rest of the folder agrees:
- `V9XHW.INI`: `Direct3D=hardware-gen5`, `Direct3DMode=hardware`,
  `EngineStatusEnable=d3d-claimed`.
- `INTELRNG.TXT`: the ring open at its reserve (`RingCtl=0000F001`,
  offset 07EF0000 of a 128 MiB mapping). This is the case
  [2026-12-04-ironlake-ring-refused-above-64-mib.md](2026-12-04-ironlake-ring-refused-above-64-mib.md)
  fixed in 1.3.0.
- Both V9XTRACE snapshots (66 s and 181 s after boot, `BuildsAgree=1`)
  were taken with the settings dialog open, before any test ran:
  `D3dContextCreates=0`. That is why there is no `V9XD7.LOG`.

Not known: whether the tests then draw correctly. No benchmark was run
before the snapshot. Nothing in the driver was changed for this.
