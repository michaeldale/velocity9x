# Pixel shader 2.0 on the HD 5450

Date: 2026-12-29. Step 4 of
[`ati-terascale-dx9.md`](../plans/ati-terascale-dx9.md).

## Decision

The HD 5000 to HD 7000 engine (not GCN) draws under DirectX 9 pixel shaders 1.1
to 2.0 and claims PixelShaderVersion 2.0. DirectX 8 programs keep their own
path. Trinity is unchanged.

- **Vertices** go as the core's 48-float vertex, through a vertex shader that
  exports eleven parameters.
- **Programs** are packed in 384 KB of the driver's window below the probes'
  part. When it is full, all are forgotten and it starts again.
- **Depth** from a shader turns on Z_EXPORT_ENABLE and moves the depth test
  after the shader, as Mesa's r600 driver does.
- **Refused and counted:** a texture that is not the kind its sampler was
  declared, volumes, and a program the translator refuses.

## Measured

W9QI0DAD, HD 5450 (`1002:68F9`), Windows 98, boot 190, one run of each:

| Check | Before | Now |
|---|---|---|
| V9XD9 | PASS, 2.0 rows not claimed | PASS; Ps20, Ps14, Ps13, Contexts, Vs20Outputs, Depth and Kill9 now run and pass |
| V9XD9 Ps20Math (new) | not there | PASS: 17 cases of rcp, rsq, exp, log, pow, frc, abs, cmp, lrp, dp2add, nrm, crs and sincos |
| V9XD9 Ps20Bias (new) | not there | PASS: levels 0, 1 and 2 |
| V9XD32, default and `/bpp16` | PASS | the same verdicts |
| dispbench DB3D8 Draw, `/quick`: passed, failed; refused | 280, 0; 3 | the same |

**`texldb` is settled.** AMD's manual says SAMPLE_LB adds a constant from the
instruction; Mesa gives it a bias per pixel in w. The card does what Mesa says:
a w of 0, 1 and 2 read levels 0, 1 and 2.

HAL SHA-256
`781af1ad0d2fe78bbdbf1b0565cfebf1e4c34db66bb0ef8f19c65b1241fa06f9`, built from
an uncommitted tree with the same source as this commit. Reports:
[V9XD9](../probe/terascale-ps20-hd5450-2026-12-29/V9XD9-ps20-boot190.TXT),
[V9XD32](../probe/terascale-ps20-hd5450-2026-12-29/V9XD32-boot190.TXT).

V9XD9's colours are read from a 16-bit back buffer and compared within 8 of
255, so these rows show the right instruction ran, not its last digits.

## Not done as planned

The plan said new instructions would run in V9XEG3D before the driver used
them. They were run in the host model and then straight in V9XD9.

## Open

- No DirectX 9 game or 3DMark03 has run.
- No other card of the group has run it.
- `texkill`, cubes and `texldp` under 2.0 have a row each at most or none.
