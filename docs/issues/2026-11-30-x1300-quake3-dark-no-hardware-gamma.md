# X1300: Quake 3 is dark and its brightness does nothing, because the RV515 row has no gamma ramp

Date: 2026-11-30. Machine: M-5CAPM3 (Radeon X1300 RV515 `1002:7146`,
Windows 98), remote help, on a8d36029 (main's driver plus the colour-key
fix). Status: open, cause found from the game's log and the code, not
fixed. Evidence: [`../probe/x1300-quake3-gamma-2026-11-30/`](../probe/x1300-quake3-gamma-2026-11-30/).

## The report

README's known issues, from the owner since 0.60.0: Quake 3 on the
X1300 "is darker than on period cards and its brightness setting does
little".

## Measured

Quake 3 1.32 (`C:\GAMES\Quake III\QUAKE3.EXE +set logfile 2`) started to
its menu, then closed by the agent. Its `qconsole.log`:

```
...WGL_3DFX_gamma_control not found
PIXELFORMAT: color(32-bits) Z(16-bit) stencil(0-bits)
GAMMA: software w/ 0 overbright bits
multitexture: disabled
```

`GAMMA: software` means Quake 3's `SetDeviceGammaRamp` did not take, so
it sets `r_overBrightBits` to 0 (the lightmaps lose their doubling, the
dark look) and `r_gamma`, the brightness slider, only acts through the
software path on textures as they load.

## Why, from the code

The `ati` family's gamma hook (`ati_hw16.c`, `v9x_ati_gamma_device`)
claims gamma only for the rows whose DAC is the Mach64's (`DAC_REGS` at
04C0h): the Rage IIC and the Mobility-M class. Every other row says no
gamma "until each has its own table writer". The X1300 (and the RS690
X1200, same AVIVO display) loads its colour table through the display
controller's LUT, which nothing here writes.

## What a fix needs

A table writer for the AVIVO rows, behind the same hook: the LUT
registers are in Linux radeon's `r500_reg.h` (local copy
`build\external\rs690\linux-radeon`): `AVIVO_DC_LUT_RW_SELECT` 6480h,
`_RW_MODE` 6484h, `_RW_INDEX` 6488h, `_30_COLOR` 6494h, `_WRITE_EN_MASK`
649Ch, `AVIVO_DC_LUTA_CONTROL` 64C0h with its black and white offsets,
and `AVIVO_D1GRPH_LUT_SEL` 6108h. Measuring it needs Quake 3's log to say
`GAMMA: hardware`, the LUT read back, and the owner's eyes (screenshots
read the frame buffer, before the LUT).
