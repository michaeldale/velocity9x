# DirectX 8: an indexed draw with a negative base vertex draws nothing on three chips

Date: 2026-12-23. Status: open, cause unknown. Measured on three
remote-help machines, all on 1.10.0.

Evidence:
[`../probe/remote-dispbench-direct3d-2026-12-23/`](../probe/remote-dispbench-direct3d-2026-12-23/),
sections `Test.Draw.IndexRange.NegativeBase.Fixed` of the DirectX 8 reports.

## Seen

dispbench draws from a real vertex and index buffer with `BaseVertex=-200`,
fixed pipeline, XYZRHW. Both probes should be `28C8DC`; both are black. No
call fails: `DrawFailures=0` and the buffers' creates and writes succeed.

| Chip | Driver | DirectX 8 pixel shaders | Result |
|---|---|---|---|
| Radeon HD 7570 (Turks) | 1.10.0 | none | **nothing drawn**, 16 and 32 bpp |
| Voodoo5 (VSA-100) | 1.10.0 | none | **nothing drawn**, 16 bpp |
| RIVA 128ZX | 1.10.0 | none | **nothing drawn**, 16 bpp |
| GMA 900 | 1.11.0, unreleased | 1.1 | drawn |
| HD 2500 | 1.9.0 | 1.1 | drawn |

The GMA 950, HD 4600, t630 and Cezanne draw it too. The test's other
`IndexRange` cases that ran pass on all five machines.

## What separates them

The three that fail are the three where DirectX 8 reports no pixel shader
version (`PixelShaderVersion=0xFFFF0000`); every chip that offers one
passes. `v9x_dp2_negative_base` handles this case for
`DRAWINDEXEDPRIMITIVE2` and is in 1.9.0 and 1.10.0 alike, so its absence is
not the reason.

## Not known

- Whether these three get the DirectX 8 DDI or an older one. If older, the
  runtime translates the draw itself, and the fault could be the runtime's.
- What the driver receives: no `V9XD7.LOG` was taken. A refusal would show
  there as `dx8-base-offset`.
- Whether a game shows it. UT2004 sends negative bases on the HD 4600.

## To do

Take the DDI log of `DB3D8 /dx8 /only:Draw.IndexRange.NegativeBase.Fixed`
on one of the three.
