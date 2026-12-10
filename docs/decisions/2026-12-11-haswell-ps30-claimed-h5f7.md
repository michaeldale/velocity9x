# PS 3.0 claimed on Haswell (H5f7): every V9XD9 row passes; the one stop does not reproduce

Date: 2026-12-11. The 4570 (HD 4600), boots 468-471. Plan:
[`haswell-ps20-ps30-pixel-shaders.md`](../plans/haswell-ps20-ps30-pixel-shaders.md),
H5f7. Evidence:
[`docs/probe/haswell-ps30-h5f-2026-12-11/`](../probe/haswell-ps30-h5f-2026-12-11/)
(`*-run7-*`, `*-run8-*`, `*-run9-*`). Before:
[`2026-12-11-haswell-ps30-stencil-h5f4.md`](2026-12-11-haswell-ps30-stencil-h5f4.md).

## What changed

Haswell's `dx9_features` is the whole `V9X_D3D_DX9_PS30_LIST`, so the
core publishes PixelShaderVersion 3.0 and the PS 3.0 caps tail. MASKZ
went in with the stencil commit. Ivy Bridge and Sandy Bridge claim none
of it (H6).

## Card

| Boot | HAL | V9XD9 | V9XD32 |
|---|---|---|---|
| 468 | this tree | stopped in Point9's shader sprite case | stopped at DirectDrawCreate |
| 470 | this tree plus two log lines | Result=PASS | not run |
| 471 | boot 468's very file, run three times | Result=PASS each time | Result=PASS |

At 470 and 471, PixelShaderVersion reads FFFF0300. Every row passes:

- Blend9, Bias9, Sampler9, Size9, Stencil9, Volume9, Point9, Line9,
  Mip9, Npot9 and PoolZ9;
- the eight Sm3 rows, among them the 512-slot Sm3Long, Sm3LodDeriv and
  Sm3VposVface.

Alpha9 reads SKIP-NOT-CLAIMED, as before: Haswell offers no A8R8G8B8
target.

## The stop at boot 468, not reproduced

V9XD9's report ended after Point9SpritePs's draw and GetBackBuffer had
returned; its lock never reported. V9XD32 then got no further than
DirectDrawCreate, and afterwards neither process was running.

- **The hypothesis was a GPU hang under the claim.** Four later runs of
  the same code, three of them the same file, do not reproduce it. It
  stays unexplained.
- **Against a hang:** the next swap's reset brought the machine back
  normally. Point9 ran in the same place in every later run.
- **For the harness:** the V9XD9 exec at 468 returned transport error 20,
  the first call after a reset dropping (seen before on this machine, in
  memory). The runner then fetched the report and started V9XD32
  straight away, possibly while V9XD9 was still running, or after the
  agent had ended it with the connection. A report cut off mid-row and
  a second D3D program stuck at start fit that. Nothing in the logs
  proves it.

If a stop like this comes back, the next step is a V9XTRACE snapshot
taken before anything else runs, to show whether the render engine is
still working.

## Next

H6: Ivy Bridge and Sandy Bridge, on their owners' machines.
