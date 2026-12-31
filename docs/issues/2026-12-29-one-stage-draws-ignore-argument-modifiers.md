# One texture stage: complement, alpha replicate, SPECULAR and BLENDTEXTUREALPHA are drawn as something else

Date: 2026-12-29. Measured on the GMA 950 netbook (W9QI2BE2), Windows 98 SE,
driver 1.14.0 unreleased (`V9XHAL.DLL` CRC32 `ECDF87D4`), dispbench 9d72711.

Status: open. Cause found by reading at `eb34359a7`; no fix tried.

## Measured

dispbench's 414 fixed-function cases through DirectX 7, 8 and 9, at 640x480
in 16 and 32 bits. The cases below fail through every interface listed, with
the same answer at both depths. `~` is `D3DTA_COMPLEMENT`, `.a` is
`D3DTA_ALPHAREPLICATE`. "Got" and "Expected" are the first sample of the
cell, RRGGBB, DirectX 8 at 32 bits.

| Case | Stage 0 | Through | Got | Expected | Drawn as |
|---|---|---|---|---|---|
| G765HQJE | SELECTARG1(TEXTURE~) | 7, 8, 9 | EE8844 | 1177BB | the texture |
| V6TAH062 | SELECTARG1(TEXTURE.a) | 7, 8, 9 | EE8844 | FFFFFF | the texture |
| AJX5JT5Z | SELECTARG1(TEXTURE.a~) | 7, 8, 9 | EE8844 | 000000 | the texture |
| P690R84C | SELECTARG2(DIFFUSE~) | 7, 8, 9 | CC7755 | 3388AA | the vertex colour |
| ACXB4V5P | MODULATE(TEXTURE~, DIFFUSE) | 7, 8, 9 | BE3F17 | 0E383E | texture x diffuse |
| HKQFCS7K | MODULATE(TEXTURE, DIFFUSE~) | 7, 8, 9 | BE3F17 | 30492D | texture x diffuse |
| WVRVYNQW | MODULATE(TEXTURE.a, DIFFUSE) | 7, 8, 9 | BE3F17 | CC7755 | texture x diffuse |
| 9ME9TY59 | MODULATE(TEXTURE, DIFFUSE.a) | 7, 8, 9 | DE7605 | 5F361B | texture x diffuse |
| BRHP16GA | MODULATE(TEXTURE, DIFFUSE.a~) | 7, 8, 9 | BE3F17 | CE763B | texture x diffuse |
| 8H19GWYN | SELECTARG2(SPECULAR) | 8, 9 | CC7755 | DD3399 | the vertex colour |
| YJCXRVHR | MODULATE(TEXTURE, SPECULAR) | 8, 9 | BE3F17 | DE2424 | texture x diffuse |
| N3DNSC82 | MODULATE(TEXTURE, SPECULAR~) | 8, 9 | BE3F17 | DE1B32 | texture x diffuse |
| PKDE834R | BLENDTEXTUREALPHA(TEXTURE, DIFFUSE) | 7, 8, 9 | BE3F17 | EE8844 | texture x diffuse |
| YDC4VRJZ | colour SELECTARG2(DIFFUSE), alpha SELECTARG1(TEXTURE), blended | 7, 8, 9 | 884E92 | CC7755 | the vertex's alpha |
| DP1K7HS4 | alpha LERP(TFACTOR, DIFFUSE, TEXTURE), blended | 8 | EE8844 | E0804F | the texture's alpha |

The last differs in kind: LERP is not in the driver's `TextureOpCaps`, so an
application that reads the caps does not use it. The other 14 are claimed.

The driver never says no: `ValidateDevice` succeeds for every row, so an
application that asks is told these draw in one pass.

What passes on the same runs, and so is not at fault:

- the same modifiers, SPECULAR and BLENDTEXTUREALPHA on stage 1, over a
  first stage;
- modifiers on the texture factor in one stage (`MODULATE(TEXTURE,
  TFACTOR~)`), and `BLENDTEXTUREALPHA(TEXTURE, TFACTOR)`;
- a complemented texture or vertex *alpha* in one stage, under a blend or
  an alpha test.

The tests are trusted: every row passes through DirectX 9 on Microsoft's
reference rasteriser and on a Windows 11 PC's own hardware, and through
DirectX 8 on that hardware.

## Cause

By reading, not traced on the machine.

`v9x_d3d_ps_fixed_tokens` (`src/display32/d3d/d3d_core.c`) gives stage 0 its
own ps.1.1 program when the fixed units cannot draw it exactly, and asks
`v9x_d3d_stage0_one_unit` whether they can. That function looks at the
colour operation only. SELECTARG1, SELECTARG2, MODULATE and
BLENDTEXTUREALPHA are "one unit" whatever their arguments, whatever the
alpha operation, and whatever the engine has.

So the draw stays on the DirectX 5 path, and `v9x_d3d_dp2_express_stage`
folds it:

- it masks both arguments with `D3DTA_SELECTMASK`, which drops complement
  and alpha replicate;
- MODULATE with the texture on one side becomes `D3DTBLEND_MODULATE`, which
  is times the vertex colour, so SPECULAR on the other side is lost;
- a select of anything but the texture binds no texture, which leaves the
  vertex colour and its alpha.

Two more parts of it:

- **BLENDTEXTUREALPHA** folds to DECALALPHA, right in DirectX 5's terms, but
  Gen3 has no one-unit program for it: "DECALALPHA needs a lerp program this
  engine does not build yet" (`d3d_i9xx.c`, at `dwTextureBlendCaps`). The
  picture is MODULATE's: `v9x_d3d_i9xx_texture_program` picks a MODULATE
  program for anything but DECAL and MODULATEALPHA, as its comment says.
- **YDC4VRJZ** is the decal Gen3 does not draw (`color_input` is 0). The
  check added in `02b2c3e15`, `v9x_d3d_state_stage0_alpha_lost`, should send
  it to a program, but answers 0 for a colour that is only passed on
  (`V9X_D3D_STATE_COLOR_PASS` falls to its default).

DP1K7HS4 does reach the program, which has no LERP and returns nothing. The
draw then falls back to the DirectX 5 path without a word.

The texture factor passes because `v9x_d3d_ps_fixed_needs` sends any stage
that reads it to a program first.

`ValidateTextureStageState` asks the same `v9x_d3d_stage0_one_unit`, hence
its wrong "one pass".

## Who else has it

The check is in the core, so by reading every engine with `draw_shader` has
the modifier and SPECULAR rows. BLENDTEXTUREALPHA and YDC4VRJZ depend on
what the engine's one-unit path draws. No card but the GMA 950 has run these
cases. Engines without pixel shaders have no program to go to; for them the
honest answer is a refusal from `ValidateDevice`.

No game is known to show it.

## Ways to fix it

1. Let `v9x_d3d_stage0_one_unit` judge the whole stage. The functions
   beside it already do: `v9x_d3d_state_stage_color` and
   `v9x_d3d_state_stage_alpha` return NONE for a modified argument or for
   SPECULAR. Beside that, answer no for DECALALPHA on an engine that does
   not claim `D3DPTBLENDCAPS_DECALALPHA`. Draws and `ValidateDevice` are
   then both put right.
2. Make `v9x_d3d_state_stage0_alpha_lost` answer 1 for a passed colour with
   an alpha that is not the vertex's, where `color_input` is 0.
3. When the program cannot be written and the units cannot draw the stage,
   refuse it in `ValidateDevice`.

To watch for: a stage whose alpha is not read (no blend, no alpha test)
should stay on the fast path; colour-keyed draws must not go to the program,
which knows no key; and the program reads black where no texture is bound
(both are noted in `v9x_d3d_ps_fixed_tokens`).

`tests/host/test_d3d_state.c` can pin 1 and 2 without a card.

## To run it again

From dispbench, one case (`F7-`, `F8-` or `F9-` for the interface, `DB3D`
for DirectX 7), then all:

```
./scripts/run-bench.ps1 -ConfigId w9qi2be2-gma950-v9x -Environment metal -EndpointHost <guest> -Tools DB3D8 -Case F8-G765HQJE
./scripts/run-bench.ps1 -ConfigId w9qi2be2-gma950-v9x -Environment metal -EndpointHost <guest> -Tools DB3D,DB3D8 -Cases cases\C2.DBC -Db3d8Interface dx8
```

Fixed means every row right and nothing else in the 414 changed.

Evidence: dispbench `docs/results/w9qi2be2-gma950-v9x`, runs
`20261229-215105` and `-215116` (DirectX 7 and 8), `-215225` and `-215232`
(DirectX 9).

## More cards, 2026-12-31

dispbench 05e7114, 640x480 at 16 bits, runs of 2026-12-31 under its `docs/results`.

The t630, HD 4600, HD 7570 and VMware have it as well: complement, alpha replicate and
SPECULAR as an argument, the same 12 of the 414 cases on each. BLENDTEXTUREALPHA is wrong on
the HD 4600 and HD 7570 also.
