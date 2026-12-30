# Alpha ADDSIGNED of two complemented arguments is drawn as the texture's alpha

Date: 2026-12-30. Measured on the GMA 950 netbook (W9QI2BE2), Windows 98 SE,
boot 545, driver 1.14.0 unreleased (`V9XHAL.DLL` CRC32 `ECDF87D4`), dispbench
a255122.

Status: open. Cause found by reading at `c251d2ba6`; no fix tried. Rare: no
program is known to ask for it.

## Measured

One stage, alpha ADDSIGNED(TEXTURE~, DIFFUSE~), `~` being
`D3DTA_COMPLEMENT`, under a blend or an alpha test. `ValidateDevice` says one
pass, and the picture is what the texture's own alpha gives.

F7-ZBA8T3A5, 32 bits, vertex alpha 44, alpha test GREATEREQUAL 88. The texture's
four bands have alpha FF, AA, 55 and 0, so the operation gives about 3B, 90, E5
and FF:

| Band | Texture's alpha | Right alpha | Should pass | Did |
|---|---|---|---|---|
| 1 | FF | 3B | no | yes |
| 2 | AA | 90 | yes | yes |
| 3 | 55 | E5 | yes | no |
| 4 | 0 | FF | yes | no |

F9-38EJXJ1S fails alike, beside a colour MODULATE. Beside colour operations that
are not one unit's, `ValidateDevice` refuses the stage, which is honest.
ADDSIGNED without complements passes (dispbench's C2 set). Microsoft's reference
rasteriser draws all of these.

## Cause

By reading, not traced on the machine.

Pixel shader 1.1 takes one modifier a source, and ADDSIGNED's half comes off as
`_bias`. `v9x_d3d_ps_fixed` (`src/display32/d3d/d3d_ps.c`) puts it on the second
argument, or on the first when the second is complemented. With both complemented
neither can take it, the program is not written, and `v9x_d3d_ps_fixed_tokens`
returns nothing. The draw then goes down the DirectX 5 path without a word: the
same silent fall-back as DP1K7HS4 in
[2026-12-29](2026-12-29-one-stage-draws-ignore-argument-modifiers.md).

`ValidateTextureStageState` does not see it for a colour that is one unit's, for
the reason given there.

## Ways to fix it

1. Write it: (1-a) + (1-b) - 0.5 is 1 - (a + b - 0.5), so add the plain
   arguments with `_bias` on one, and invert the result in a second
   instruction. ADDSIGNED2X is not the same trick: 2 x (1.5 - a - b) needs the
   result taken from 1 before it is doubled.
2. Or refuse it in `ValidateDevice` whenever the program cannot be written,
   way 3 of the record above, which covers any other such stage too.

`tests/host` can pin either without a card.

## Who else has it

The writer is in the core, so by reading every engine with `draw_shader`. Only
the GMA 950 has run the cases.

## To run it again

dispbench's `cases\C3.DBC`, cases 20MMSWXJ, F6KWWNM0 and ZGGSYMER near its head.

Evidence: dispbench `docs/results/w9qi2be2-gma950-v9x`, runs `20261230-004942`
(DirectX 7) and `-005234` (DirectX 9), each with its own `CASES.DBC`.
