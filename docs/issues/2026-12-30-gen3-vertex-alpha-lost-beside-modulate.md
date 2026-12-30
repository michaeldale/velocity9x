# Gen3: a texture multiplied by the vertex colour is faded by its own alpha, not the vertex's

Date: 2026-12-30. Measured on the GMA 950 netbook (W9QI2BE2), Windows 98 SE,
boot 545, driver 1.14.0 unreleased (`V9XHAL.DLL` CRC32 `ECDF87D4`), dispbench
a255122.

Status: open. Cause found by reading at `c251d2ba6`; no fix tried.

## Measured

One texture stage, colour MODULATE(TEXTURE, DIFFUSE), alpha
SELECTARG2(DIFFUSE), a texture that has alpha, under a blend or an alpha test
that reads it. The blend or test uses the texture's alpha. The same through
DirectX 7, 8 and 9, at 16 and 32 bits. A plain way to fade a textured thing.

32 bits; "got" and "expected" are the first three samples, one from each of
three bands of the texture, whose alphas are FF, AA and 55.

| Case | Vertex | Blend | Got | Expected |
|---|---|---|---|---|
| F7-F4C86AHC | 66EEDD11 | SRCALPHA, INVSRCALPHA | DE7605 619E53 798881 | AA8B68 6B9D69 717F6C |
| F8-TSTHE6G6 | 44CC7755 | SRCALPHA, INVSRCALPHA | BE3F17 5D7661 767D90 | 978183 728786 767D90 |
| F8-8PZPYZJD | 66EEDD11 | SRCALPHA, ONE | FFFF49 88FF48 7BC248 | BFD946 7FEB47 86CD4A |
| F9-XY9XFG5E | 44CC7755 | SRCALPHA, INVSRCALPHA | BE3F17 4D7E32 5D8946 | 7E8E38 59943B 5D8946 |

In every one the picture is, within a step, what the texture's alpha gives.
`ValidateDevice` accepts them. Microsoft's reference rasteriser and a Windows
11 PC's own driver draw all of them as expected.

Beside another colour operation than MODULATE the same alpha is right.

## Cause

By reading, not traced on the machine.

The core works it out: `v9x_d3d_state_stage0_alpha_diffuse` sets
`context->texture_alpha_diffuse`, which reaches the engine as
`draw->texture.alpha_diffuse`. The comment there says the rest: "Engines that
read texture.alpha_diffuse honour it; the rest draw the DX5 blend as before."

`v9x_d3d_i9xx_texture_program` (`src/display32/d3d/d3d_i9xx.c`) does not read it.
For a MODULATE it looks at the texture's format alone, and one with alpha gets
`V9X_I9XX_TEXPROG_MODULATE_TEXALPHA`.

Nothing else catches it. `v9x_d3d_state_stage0_alpha_lost`, which sends a lost
alpha to a pixel-shader program, answers for MODULATE only when the alpha is one
no unit has; the vertex's is one it knows.

## Who else has it

By reading, of the engines' own sources `alpha_diffuse` is read in
`d3d_eg_map.c`, `d3d_nv34_map.c` and `d3d_ga102_map.c` only. Whether the others
get the vertex's alpha some other way was not looked into, and no card but the GMA
950 has run these cases.

## A way to fix it

`V9X_I9XX_TEXPROG_MODULATE_DIFFALPHA` is that very program, with its fog form,
and is already used for formats without alpha. In
`v9x_d3d_i9xx_texture_program`, answer it for a MODULATE with
`draw->texture.alpha_diffuse` set, before the format is looked at.

To watch for: MODULATEALPHA and DECAL are decided first and should stay so, and
a colour-keyed draw may need the texture's alpha for its key.

No game is known to show it.

## To run it again

From dispbench (`F7-` with `DB3D`, `F8-` and `F9-` with `DB3D8`):

```
./scripts/run-bench.ps1 -ConfigId w9qi2be2-gma950-v9x -Environment metal -EndpointHost <guest> -Tools DB3D,DB3D8 -Cases cases\C3.DBC -Db3d8Interface dx8
```

Case 8PZPYZJD is among the first in that file. Fixed means it and E8QFJBT7
(the same under an alpha test) are right and nothing else changed.

Evidence: dispbench `docs/results/w9qi2be2-gma950-v9x`, runs `20261230-004942`
(DirectX 7), `-005109` (8) and `-005234` (9), each with its own `CASES.DBC`.
