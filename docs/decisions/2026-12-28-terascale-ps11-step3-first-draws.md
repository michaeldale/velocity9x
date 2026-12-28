# TeraScale pixel shaders, step 3: translated 1.1 programs draw right on an HD 5450

Date: 2026-12-28. Machine: W9QI0DAD, HD 5450 (Cedar, 1002:68F9), Windows 98
SE, boot 168. Plan: [ati-terascale-ps11](../plans/ati-terascale-ps11.md).
Files: [w9qi0dad-cedar-ps11-2026-12-28](../probe/w9qi0dad-cedar-ps11-2026-12-28/).
Probe build `8906a253-dirty`: that commit plus this step's own changes.

## Result

`V9XEG3D /ps11:N` translates pixel shader 1.1 program N with `ts_ps11.c`,
encodes it with `eg_shader.c`, draws a 48x40 rectangle with it outside the
HAL, and judges each pixel against the reference interpreter. Seven programs
at two depths: no bad pixel, nothing written outside the rectangle.

| Program | Dwords | Registers | Judged of 1920 | Worst step, 32 bpp | Worst step, 565 |
|---|---|---|---|---|---|
| 0 Arith | 268 | 9 | 1920 | 1 | 1 |
| 1 FourTex | 196 | 11 | 840 | 1 | 0 |
| 2 Kill | 100 | 7 | 1537 (317 killed) | 0 | 0 |
| 3 Bem | 104 | 8 | 1303 | 0 | 1 |
| 4 Cnd | 94 | 5 | 1920 | 0 | 0 |
| 5 Fog | 140 | 7 | 1572 | 1 | 1 |
| 6 Largest | 844 | 21 | 853 | 1 | 1 |

The tolerance is two steps of 255, and one step of 31 or 63 at 565. An
unjudged pixel samples within 0.05 texel of a texel's edge, or has a kill
coordinate within 0.01 of zero, where nearest sampling or the kill could
rightly go either way.

Every run's fence arrived, and `GRBM_STATUS` read `00003828` and `CP_ME_CNTL`
`14000000` (halted again) afterwards, as after the fixed-function draw
`/d3dtex`, which passed before and after the series. The CP was halted when
the first run started, so the HAL had not started it in that boot.

Each combination was run once.

## What this confirms on silicon

- Four vector slots a group, the clause splits, `KILLGT`, the constant
  buffer (`SQ_ALU_CONST_CACHE_PS_0`, `SQ_ALU_CONST_BUFFER_SIZE_PS_0`, units
  of 256 bytes) and dependent texture reads.
- Red in `x`: textures sampled Z Y X W, the target written with `COMP_SWAP`
  ALT (8888) or STD_REV (565).
- The wide vertex shader: 112-byte vertices, six parameters, each pixel
  shader input matched to its export by semantic. `MEGA_FETCH_COUNT` is six
  bits, 64 bytes at most, so it fetches once for each 16 bytes.
- 21 registers in one pixel shader, the most step 2 found a program to need.

## The host ran the same draws first

`tests/host/test_eg_ps11_draw.c` reads the probe's own packets back into
registers, runs both shaders in the shader core model for each pixel, and
gives the result to the probe's judge. All 14 passed there before the card
was used. Six faults put into the packets (channel swap, input semantic,
texture address, texture channel order, constant address, kill enable) each
make the judge report bad pixels.

## What it does not show

- Largest needs 18 registers as translated. The probe moves them up by three
  to reach 21, the most found, because the programs that take 19 to 21 read
  cube maps, which nothing binds before step 6.
- Every vertex has position w 1: perspective correction with these inputs is
  untested. Largest does divide its coordinates by a varying w.
- Cube maps, signed bump formats, linear filtering, mip chains, blending and
  the depth buffer are not used.
- No game or Direct3D program uses a shader yet: the HAL is unchanged.
- One card. Other Evergreen and Northern Islands parts have not run this.

## Gates

`build-host.ps1`, `run-checks.ps1 -SkipHostTests` and
`build-evergreen-cp-probe.ps1` passed.
