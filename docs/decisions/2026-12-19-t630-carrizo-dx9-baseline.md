# The t630's Carrizo before the DirectX 9 work: a DirectX 7 device

Date: 2026-12-19. Step 0 of
[ati-carrizo-dx9-3dmark03.md](../plans/ati-carrizo-dx9-3dmark03.md).

## Machine and driver

HP t630 W9QI1ED7: AMD GX-420GI, Radeon R7E `1002:9874` SUBSYS
`8158103C`, Win98 SE, agent 0.20.1 on 10.0.1.202, boot 5. Desktop
1920x1080x16. The driver is the one the machine arrived with, the
1.9.0 ati set by its INF date (12-17-2026); not hash-matched to the
release. Installed hashes, for the next comparison:

- `V9XHAL.DLL` 1,813,504 bytes, SHA-256 `4BD9A771...E7108FB600`
- `V9XDISP.DRV` 99,526 bytes, SHA-256 `CB9CD5B9...FE219693B216`

Probes built from `carrizo-dx9` at c2a71958 (V9XD32, V9XD9; the probes
do not depend on the driver build).

## 3DMark03 3.6.2 (earlier the same day)

Warnings in this order: no multitexturing with at least two textures,
no cube textures, no DXT1/DXT3, no framebuffer alpha, no stencil; then
"Your system cannot run any game test of 3DMark03", then "Timer
hardware not found", and it exited. DirectX 9.0c (4.09.00.0904).

## V9XD32

`Result=PASS`, `Failures=0`, at 32 bpp and with `/bpp16`. The DX9
items it would test are skipped, which is the Carrizo's device as
built (`v9x_d3d_vi_limits` in `d3d_vi.c`):

| Test | Result | Why |
|---|---|---|
| T12 two stages | `SKIPPED-ONE-STAGE` | `T12BlendStages=1` |
| T24 stencil | `SKIPPED-NO-D24S8` | no D24S8 published |
| T19 pixel shaders | `SKIP-NO-PS` | no DDI 8; `T19FfDxt5Verdict=skip-no-dxt` |
| T18 TnL device | `NO-TNL-DEVICE` | as on every chip without TnL |
| T13, T14, T15, T16, T21 | `PASS` | |

DirectX 8 caps through the probe's T17: DevCaps `00082650`,
TextureFilterCaps `0303033F`.

## V9XD9

`Result=NO-DEVICE`: `CreateDeviceHr=0x8007000E` on the HAL.
`PixelShaderVersion=0xFFFF0000` (none), `VertexShaderVersion=0xFFFE0000`,
one simultaneous render target, `MaxSimultaneousTextures` 1
(`Caps27`). There is no DirectX 9 device to test, so no row ran.

## Files

[`../probe/t630-carrizo-baseline-2026-12-19/`](../probe/t630-carrizo-baseline-2026-12-19/):
`V9XD32-32.TXT`, `V9XD32-16.TXT`, `V9XD9.TXT`.

## Not covered

- "Timer hardware not found" was not looked at; QPF was not read on
  this boot.
- No game run beyond the 3DMark03 start.
