# DOTPRODUCT3 as a colour operation leaves the alpha to the alpha operation

Date: 2026-12-29. Measured on the GMA 950 netbook (W9QI2BE2), Windows 98 SE,
driver 1.14.0 unreleased (`V9XHAL.DLL` CRC32 `ECDF87D4`), dispbench 9d72711.

Status: open. Cause found by reading at `eb34359a7`; no fix tried.

## Measured

One case, K00YFN6C: `D3DTOP_DOTPRODUCT3(TEXTURE, DIFFUSE)` as the colour
operation, `SELECTARG1(TEXTURE)` as the alpha operation, vertex colour
99CCAA66, alpha test GREATER 80h, over a 3377BB background. The first four
samples, with texture alphas of FF, 88, 44 and 00:

| | 1 | 2 | 3 | 4 |
|---|---|---|---|---|
| Got | A2A2A2 | 000000 | 3377BB | 3377BB |
| Expected | A2A2A2 | 3377BB | 3377BB | ADADAD |

Expected: the dot product is the pixel's alpha, so A2 and AD pass the test
and 00 does not. Got: the texture's alpha is, so FF and 88 pass and 44 and
00 do not. The colours are right.

The same through DirectX 7 and 8, at 16 and 32 bits. Through DirectX 9 the
case is not drawn, because `ValidateDevice` fails for every alpha-tested
draw (the record on Gen3's `AlphaCmpCaps`). The case needs an alpha test to
show the fault, so dispbench files it as "unclaimed"; DOTPRODUCT3 itself is
claimed.

## What Direct3D means

The DirectX 9 documentation of `D3DTOP_DOTPRODUCT3` says the sum is
replicated to all colour channels, including alpha.

`docs/decisions/2026-12-11-doom3-step2-shader-draw-design.md`, decision 5,
left open whether Direct3D's colour DOTPRODUCT3 also writes alpha: "recalled
both ways in this tree's comments". Measured now: this case is right through
DirectX 9 on Microsoft's reference rasteriser, and through DirectX 8 and 9
on a Windows 11 PC's own hardware. All three write it, and the alpha
operation of that stage is ignored.

## Cause

By reading. `v9x_d3d_psf_stage` (`src/display32/d3d/d3d_ps.c`) writes one
`dp3` to all four channels only when the alpha operation is also DOTPRODUCT3
on the same arguments. Otherwise the `dp3` is masked to the colour and the
alpha operation is written after it.

The program writer is shared, so by reading every engine with pixel shaders
has it. Only the GMA 950 has run the case.

No game is known to show it. It matters where something reads the alpha: a
blend, an alpha test, or a later stage reading CURRENT's alpha.

## Way to fix it

In `v9x_d3d_psf_stage`, when the colour operation is DOTPRODUCT3, write the
`dp3` to every channel and skip the alpha operation. `v9x_d3d_ps_fixed_white`
should then not check that stage's alpha operation either, since one the
program cannot write would refuse a stage that does not use it.

To watch for: the change must be for Direct3D's stages alone. OpenGL's
`DOT3_RGB` writes colour only and keeps its own alpha combine, and the ICD
states it just so: a colour DOTPRODUCT3 beside another alpha operation
(`v9x_gl_combine_stage`, `src/opengl/gl_combine.c`). The render interface
hands those stages to the same `v9x_d3d_ps_fixed`, which cannot tell the two
apart today, so changing it for all would break `DOT3_RGB`.

## To run it again

From dispbench (`F7-` with `DB3D` for DirectX 7):

```
./scripts/run-bench.ps1 -ConfigId w9qi2be2-gma950-v9x -Environment metal -EndpointHost <guest> -Tools DB3D8 -Case F8-K00YFN6C
```

Evidence: dispbench `docs/results/w9qi2be2-gma950-v9x`, runs
`20261229-215105` and `-215116`.

## More cards, 2026-12-31

dispbench 05e7114, 640x480 at 16 bits, runs of 2026-12-31 under its `docs/results`.

K00YFN6C fails on the t630, HD 4600, HD 7570 and VMware, through DirectX 7 and 9, and is
claimed there.
