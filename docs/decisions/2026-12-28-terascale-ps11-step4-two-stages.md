# TeraScale pixel shaders, step 4: two texture stages on an HD 5450

Date: 2026-12-28. Machine: W9QI0DAD, HD 5450 (Cedar, 1002:68F9), Windows 98
SE. Plan: [ati-terascale-ps11](../plans/ati-terascale-ps11.md). Files:
[w9qi0dad-cedar-two-stages-2026-12-28](../probe/w9qi0dad-cedar-two-stages-2026-12-28/).

Before: the `ati` package of `1cd93c9b`, boot 168. After: `8906a253-dirty`,
which is `946121d4` plus this step's changes, boot 169, 9 of 9 files
hash-checked. The same V9XD32 and V9XDDP binaries ran both times.

## Result

| Check | Before | After |
|---|---|---|
| V9XD32 T12 (two textures: ADD, MODULATE), 32 and 16 bpp | SKIPPED-ONE-STAGE | PASS |
| V9XD32 T13, its two-unit volume half, 32 and 16 bpp | not run | PASS |
| Every other V9XD32 verdict, also with `/ddi6` and `/ddi7` | PASS | the same |
| V9XDDP, desktop at 16 and 32 bpp, 990 lines each | COMPLETE | the same but for kernel addresses, handles and vblank timing |

T12 and T13 report `engine-two-unit`: the card combined the textures, not
the core in two passes. DirectX 8 and 9 now read two blend stages, two
simultaneous textures and the ADD texture operation.

## How it draws

A draw with a second unit runs a translated pixel shader. Its two combines
are written as a pixel shader 1.1 program (`v9x_d3d_eg_combine_program`) and
go through step 2's translator, so no second shader generator was added.
Colour: REPLACE, MODULATE, DECALALPHA, ADD. Alpha: FRAGMENT, REPLACE,
MODULATE. Specular and fog follow. Any other operation, or a colour key to
test on either texture, is refused and counted.

Shaders are kept in 128 slots of 4 KiB in the CP's window, keyed by the
combines and fog, and taken round when all are used. Step 5 uses the same
cache.

Trinity shares this engine but nothing relocates a translated shader for it
yet, so it has its own ops table with one stage
(`V9X_D3D_SELECT_EVERGREEN_TRINITY`). Its two extra vertex shader slots are
not written.

## Checked on the host first

`test_combines` runs all 576 forms (16 colour pairs, 9 alpha pairs, with
and without specular and fog) from a Direct3D vertex to the exported colour
in the shader core model, against the arithmetic written out in the test.
`test_eg_ps11_draw.c` checks the packets for a mip chain.

## What it does not show

- T12 and T13 use ADD and MODULATE. DECALALPHA, the alpha operations, fog
  and specular with two textures were checked in the model only.
- Mip chains and linear filtering under a translated shader were not judged
  on the card.
- No game was run on this build.
- One card. HD 5570, 5770, 7470 and 7570 take the same path and have not
  run it.

## Gates

`build-host.ps1` and `run-checks.ps1 -SkipHostTests` passed.
