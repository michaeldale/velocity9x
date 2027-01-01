# GMA 950: the driver claims no alpha comparison, and DirectX 9's ValidateDevice fails for every alpha-tested draw

Date: 2026-12-29. Measured on the GMA 950 netbook (W9QI2BE2), Windows 98 SE,
driver 1.14.0 unreleased (`V9XHAL.DLL` CRC32 `ECDF87D4`), dispbench 9d72711.

Status: open. The missing claim is certain. That it is what makes
`ValidateDevice` fail was inferred; the code of `d3d9.dll` confirms it (2027-01-01):
with the alpha test on, the runtime looks `D3DRS_ALPHAFUNC` up in `AlphaCmpCaps` and
returns E_FAIL itself when it is not there
([the same rule for dithering](2027-01-01-fear-black-rooms.md)). Setting the field has not
been tried.

## Measured

The driver reports `AlphaCmpCaps` 0 in DirectX 7, 8 and 9: no alpha
comparison at all. It has in every GMA 950 report dispbench holds, back to
2026-10-24. The value was seen in November and set aside
(`docs/decisions/2026-11-14-dot3-and-bump-env-stage-ops.md`).

The alpha test itself works. Of dispbench's 34 alpha-tested cases, 33 are
right through DirectX 7 and through DirectX 8, at 16 and 32 bits. The other,
K00YFN6C, is a DOTPRODUCT3 fault with its own record.

Through DirectX 9, `IDirect3DDevice9::ValidateDevice` returns `80004005`
(E_FAIL) for all 34. dispbench does not draw a case that fails there, so
whether DirectX 9 draws them right is **not known**.

The two older DB3D8 tests that use an alpha test agree, across every machine
that recorded them through DirectX 9:

| Machine | `AlphaCmpCaps` | FillAlphaTest | FillStage.Lightmap |
|---|---|---|---|
| GMA 950, Velocity9x (2 runs, 22 December) | 00000000 | 80004005 | 80004005 |
| HD 4600, Velocity9x (2 runs) | 000000FF | OK | OK |
| VMware SVGA3D, Velocity9x (7 runs) | 000000FF | OK | OK |
| Rage 128, ATI's driver (1 run) | 000000FF | OK | not run |

Through DirectX 8 both pass on the GMA 950 too.

## Cause

`src/display32/d3d/d3d_i9xx.c` fills `dwZCmpCaps` and never assigns
`dwAlphaCmpCaps`, so it stays 0. Most other engines assign it the same
value as `dwZCmpCaps`. Two publish none on purpose or by a stated limit:
`d3d_mga.c` assigns 0, and the ViRGE has no alpha test. The caps built for
DirectX 8 in `d3d_core.c` copy the field.

The engine does emit the test: `v9x_i9xx_alpha_test_bits`
(`src/common/i9xx_depth.c`) takes all eight functions, through the same
mapping the depth test uses.

*Inferred:* the E_FAIL is the DirectX 9 runtime's, checking the comparison
against the caps. The driver's own `ValidateTextureStageState` has no path
that returns 80004005.

## What it may cost

A program that reads the caps before using an alpha test will not use one on
this chip, or will pick another way to draw cut-outs. A DirectX 9 program
that stops on a failed `ValidateDevice` will stop. No program is known to do
either.

## Way to fix it

Assign it beside `dwZCmpCaps`, as the other engines do:

```c
shared->d3d_global.hwCaps.dpcTriCaps.dwAlphaCmpCaps =
    shared->d3d_global.hwCaps.dpcTriCaps.dwZCmpCaps;
```

All eight are backed by measurement in DirectX 7 and 8. It changes what
every program is told, so games and 3DMark that read the caps may take a
path they have not taken here before: worth a round of them after it.

## To run it again

From dispbench:

```
./scripts/run-bench.ps1 -ConfigId w9qi2be2-gma950-v9x -Environment metal -EndpointHost <guest> -Tools DB3D8 -Cases cases\C2.DBC -Db3d8Interface dx9
```

Fixed means `AlphaCmpCaps` is 000000FF and the 34 cases are drawn and right,
K00YFN6C excepted. If `ValidateDevice` still fails, the inference is wrong.

Evidence: dispbench `docs/results/w9qi2be2-gma950-v9x`, runs
`20261229-215105` and `-215116` (DirectX 7 and 8), `-215225` and `-215232`
(DirectX 9), `20261222-091837` and `-092104` (the older tests).
