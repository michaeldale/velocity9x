# GMA 950 OpenGL: glColorMask of some channels draws nothing, or writes all of them

Date: 2026-12-30. Measured on the GMA 950 netbook (W9QI2BE2), Windows 98 SE,
boot 547, driver 1.14.0 unreleased (`V9XHAL.DLL` CRC32 `ECDF87D4`), 640x480 at
32 bits, C2 at 16 as well, dispbench ccc3d22 and 50077b7.

Status: open. Cause by reading at `515d0eeec`. No fix tried.

## Measured

A draw that writes only some of red, green and blue leaves the target as it was: 6 of
6 state cases, and most of the 67 combinations and 37 sequences with such a mask that
are wrong. 10 of the combinations write all three channels instead.

## Cause

- Nothing drawn: `v9x_d3d_i9xx`'s test of what it can draw (`d3d_i9xx.c`, at
  `draw->write_mask != 7ul`) refuses every mask but all and none, and the front end
  has nothing else to draw it with. The log says `refused ... mask=6`.
- All written: a stage that goes through the combiner takes the shader draw. By
  reading, nothing on that way looks at the mask on this chip.

The chip is thought to have a write disable for each channel in S5, which the driver
sets for the stencil already; that was not checked against its documents. Other cards
were not measured; GA102's engine maps the bits, by reading.

No game is known to show this.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId w9qi2be2-gma950-v9x -Environment metal -EndpointHost <guest> -Tools DBGL -Mode 640x480x16 -Cases cases\C2.DBC
```

Fixed means every `cwrite=` case is right.

Evidence: dispbench `docs/results/w9qi2be2-gma950-v9x`, runs `20261230-173156`, `-173518`, `-174031` and
`-181611`.
