# The decal stage on the HD 5450: V9XD9 passes

Date: 2026-12-29. Follows
[the DDI 9 record](2026-12-29-terascale-ddi9-hd5450.md).

## Decision

A stage 0 that takes the vertex's colour and the texture's alpha is drawn by
the Evergreen engine's built pixel shader, as two new ops: alpha the texel's,
or the texel's times the vertex's. `color_input` is now 1 for HD 5000 to HD
7000 and for Trinity, whose engine runs the same shader relocated for Cayman.

## Cause

`color_input` was 0, so the core bound no texture for such a stage and the
cut-out in its alpha was lost: V9XD9's TexAlpha9Decal read `FF00FC00` where
`FF308860` is right. The older driver did the same, so this is not from DDI 9.

## Measured

W9QI0DAD, HD 5450 (`1002:68F9`), Windows 98, boot 189, one run of each:

- V9XD9 `Result=PASS`, no failing row. TexAlpha9Decal reads `FF308860`,
  exact. Rows for shaders 1.3 and up, stencil, volumes, floats and depth
  textures say they are not claimed.
- V9XD32 passes in its default form and with `/bpp16`, verdicts unchanged.

HAL SHA-256
`0935d7502358c3a3fee86c1995777f2691d564ef075d28b0f64d60b780295e52`, built from
an uncommitted tree with the same source as this commit. The V9XD9 report is
[`V9XD9-decal-boot189.TXT`](../probe/terascale-ddi9-hd5450-2026-12-29/V9XD9-decal-boot189.TXT).

The host tests were extended first and failed (19 checks), then passed: every
form of the shader against its arithmetic in the shader-core model, with
specular, fog and colour key; the mapping; and the Cayman relocation.

## Open

- The product form (`INPUT_MODULATE`) has run in the model only.
- Not run on Trinity or on any other card of the group.
- The GMA 950 fails the same V9XD9 row for the same reason (`d3d_i9xx.c`,
  `color_input` 0). Its pixel shaders are another design; not changed here.
