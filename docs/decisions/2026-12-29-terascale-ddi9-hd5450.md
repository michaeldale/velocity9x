# DDI 9 on the HD 5450, shaders unchanged

Date: 2026-12-29. Step 1 of
[`docs/plans/ati-terascale-dx9.md`](../plans/ati-terascale-dx9.md).

## Decision

The Evergreen engine (HD 5000 to HD 7000, not Trinity and not GCN) answers the
DirectX 9 handshake. DirectX 9 programs get D3DCAPS9, scissor and sized points
from the shared core. The claimed pixel shader version stays 1.1.

Two things had to come with it:

- **Lightweight mip chains.** The DirectX 9 runtime creates only the top
  surface of a mip chain and expects the driver to place the other levels. The
  engine now places the whole chain in one block and records where each level
  is. DXT is left out: its levels are tiled, and the top alone is placed, as on
  GCN.
- **`V9X_D3D_DX9_POINT`.** At DDI 9 the runtime leaves the cut of
  pre-transformed triangles to 0 <= z <= 1 to the driver. The core does that
  cut only for an engine with this bit.

## Measured

W9QI0DAD, HD 5450 (`1002:68F9` family, Cedar), Windows 98, 16 bpp back buffers.
V9XD9 once and V9XD32 in its default form and with `/bpp16`, per boot. Each
boot had one run.

| Test | Boot 186, before (DDI 8) | Boot 187, DDI 9 alone | Boot 188, with POINT |
| --- | --- | --- | --- |
| Scissor | not claimed | pass | pass |
| Point9Size, Psize, Clamp | fail | pass | pass |
| Point9SpriteFf | fail | fail | pass |
| Mip9 | pass | pass | pass |
| Clip9TlZFf | pass | **fail** | pass |
| TexAlpha9Decal | fail | fail | fail |
| V9XD32, both forms | pass | pass | pass |

The boot 188 HAL has SHA-256
`5eb23ed5a10420021570c1ae974cc5ed12a0b95e68f6f12483ba73144deef707`, built from
an uncommitted tree with the same source as this commit. Reports are in
[`docs/probe/terascale-ddi9-hd5450-2026-12-29/`](../probe/terascale-ddi9-hd5450-2026-12-29/).

## What the evidence killed

"DDI 9 alone changes nothing for a program that uses no DirectX 9 feature."
Clip9TlZFf passed at DDI 8 and failed at DDI 9 with the same drawing code.

## Open

- TexAlpha9Decal, so V9XD9 as a whole, still fails, as it did before. The stage
  takes the vertex's colour and the texture's alpha; this engine did not say it
  can draw that (`color_input`), so the core binds no texture.
- Not run: 3DMark, the DirectX 9 debug runtime, a DirectX 9 game, any other
  card of the group. DirectX 9 programs that ran at DDI 8 now run at DDI 9 on
  all of them.
