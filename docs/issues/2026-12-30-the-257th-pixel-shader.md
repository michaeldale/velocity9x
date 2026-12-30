# The 257th pixel shader 1.1 alive at once is not kept, and its draws come out wrong

Date: 2026-12-30. Measured on the GMA 950 netbook (W9QI2BE2), Windows 98 SE,
boot 545, driver 1.14.0 unreleased (`V9XHAL.DLL` CRC32 `ECDF87D4`), dispbench
815c6b9.

Status: open. Cause found by reading at `c251d2ba6`; no fix tried. No program is
known to make so many.

## Measured

dispbench makes many ps.1.1 shaders, each giving a colour of its own, keeps them
all, then draws a square with each. Through DirectX 8 and 9, at 16 and 32 bits:

| Shaders alive | Squares wrong | First wrong |
|---|---|---|
| 64 | 0 | |
| 300 | 44 | the 257th |
| 1,000 | 744 | the 257th |
| 5,000 | 4,743 | the 257th |

Every `CreatePixelShader` succeeds. What the wrong squares show was not kept, but
one of the 4,744 past the 256th counts as right, and the background is within
tolerance of just one of the colours: as if none of them is drawn.

5,000 vertex shaders 1.1, 5,000 textures and 5,000 vertex buffers at once are all
right on the same runs. Microsoft's reference rasteriser and a Windows 11 PC's own
driver draw all 5,000 pixel shaders.

## Cause

By reading. `V9X_D3D_PS_TABLE_SLOTS` (`src/display32/d3d/d3d_ps.h`) is 256: "A
full table, or a program the parser refuses, creates nothing." The refusal goes to
the log as `ps-refused`, and a draw under a shader the table does not hold goes to
`v9x_d3d_ddi8_shader_draw`, which counts it and draws nothing.

The table is of every context, so two programs share the 256.

## Who else has it

By reading every engine that takes DirectX 8's pixel shaders. The table of 2.0 and
3.0 programs is another (`d3d_ps9.h`), with slots and a pool of its own; it was not
tried.

## Ways to fix it

- A larger table, after a look at what `v9x_d3d_ps_find` costs when it is full: it
  is searched for each draw.
- Or keep the tokens of what does not fit and parse them again when the shader is
  next set, in the place of the one longest unused.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId w9qi2be2-gma950-v9x -Environment metal -EndpointHost <guest> -Tools DB3D8 -Cases cases\C4.DBC -Case F8-DE5G41TN -Db3d8Interface dx8
```

Evidence: dispbench `docs/results/w9qi2be2-gma950-v9x`, runs `20261230-114028`,
`-114119` (DirectX 8), `-114256`, `-114357` (9), `DB3D8.JNL`.
