# Exponential table fog of a density under 1 goes by w even where Direct3D means z

Date: 2026-12-30. Measured on the GMA 950 netbook (W9QI2BE2), Windows 98 SE,
boot 545, driver 1.14.0 unreleased (`V9XHAL.DLL` CRC32 `ECDF87D4`), dispbench
815c6b9.

Status: open question on the rule in
[2026-10-14](../decisions/2026-10-14-table-fog-per-vertex.md), which asks for a
second game before it is settled.

## Measured

A pre-transformed quad at z 0.5 with rhw 1, an affine projection matrix (the
identity) set, FOGTABLEMODE EXP.

| Density | Fogged as | Factor drawn | Direct3D's |
|---|---|---|---|
| 2.5 | z | 0.29 | 0.29 |
| 0.8 | w, which is 1 here | 0.45 | 0.67 |

EE8844 fogged toward 2266EE comes out 7E75A1 instead of AB7D7C, through DirectX 7, 8
and 9 alike. Microsoft's reference rasteriser and a Windows 11 PC's own driver give
the second.

## Why the driver does it

`v9x_d3d_fog_table_depth` (`src/display32/d3d/d3d_fog.c`) takes w for EXP and EXP2
when the density lies between 0 and 1, since Thief II gives 0.0107 in eye units. The
decision has the reason: Direct3D fogs by w under a perspective projection and by z
under an affine one, and a density under 1 "cannot fog device Z visibly: EXP reaches
at most 63% at the far plane".

It can be seen: at 0.8 the far plane is 55% fogged. So a program that fogs by z,
lightly, is fogged by w; where rhw is 1 throughout, as for flat drawing, evenly and
as if at the far plane.

LINEAR has the same kind of rule, by its end. dispbench's cases do not cross it.

## A better sign, if it holds

The runtime knows the projection and tells the driver the near and far w: the
DrawPrimitives2 record WINFO, which `d3d_core.c` already reads for the W buffer. If an
affine projection can be told from a perspective one by it, the guess is not needed.
Not measured: what Windows 98's runtimes send for an affine matrix, and whether Thief
II, by its interface, gets the record at all.

## Next

1. Log WINFO's two numbers on the netbook for an identity projection and for a
   perspective one, through DirectX 7 and 8.
2. Thief II once more under any new rule.

No game is known to show it.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId w9qi2be2-gma950-v9x -Environment metal -EndpointHost <guest> -Tools DB3D8 -Cases cases\C4.DBC -Case F8-2FV4M8BG -Db3d8Interface dx8
```

Evidence: dispbench `docs/results/w9qi2be2-gma950-v9x`, runs `20261230-114028` to
`-114357`, the answers with `fog=applied-twice`: that name is dispbench's nearest known
mistake, which gives the same colour at this density and depth, and not what happens.
