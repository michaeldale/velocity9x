# Carrizo cubes, volumes, L16 and PS 3.0: V9XD9 passes, 3DMark03 starts clean

Date: 2026-12-20. Step 6 of
[ati-carrizo-dx9-3dmark03.md](../plans/ati-carrizo-dx9-3dmark03.md).
Machine: HP t630 W9QI1ED7, Radeon R7E `1002:9874`, desktop 1920x1080x16.
Before: [step 5](2026-12-20-carrizo-dxt.md) (PS 2.0; cubes, volumes and
SM3 rows not claimed; 3DMark03 warning of cubes and DXT).

## What changed

The Carrizo's limits clear `cube_textures_off` and claim
`V9X_D3D_DX9_VOLUME` and `luminance16`, all as the Oland has them:

- **Cubes:** the Oland's linear layout, eight face slots a level once
  there are levels (`v9x_vi_3d_cube_layout`).
- **Volumes:** the Oland's placement (`v9x_vi_3d_volume_layout`).
- **L16:** IMG_DATA_FORMAT_16 with an X, X, X, 1 swizzle.

`vi_3d.c`'s GFX6-8 T# writes LAST_ARRAY in word 5 and DEPTH in word 4,
where GFX8 has them as SI does. With volumes the PS 3.0 list is whole,
so the core claims PS 3.0, and the Carrizo runs the ps_3_0 lowering for
the first time.

## Run: 46727ab3, boot 13

Clean build, installed by the release runner (9 of 9 files, `reset` 12
to 13).

- V9XD32 `Result=PASS` at 32 and 16 bpp. **T19 Cube `pass`** at both
  depths (it skipped before, not claimed). Only FfBemL8 and FfBemL6
  skip (`skip-no-texop`: no luminance bump format, as on the Oland). T24
  PASS, T12 `FF`.
- V9XD9 **`Result=PASS`**, 154 PASS rows (137 before).
  `PixelShaderVersion` `FFFF0300`.
  - **Volume9 PASS** (PsSlices).
  - **Every Sm3 row PASS**: Outputs, Flow, VposVface, LodDeriv,
    Constants (C40 included), Temps, Long (512 slots), and Limits
    (Nest24, Nest24False, Loop4).
  - Only PoolZ9 still has no device (out of video memory, step 7b).
- Formats9: DXT1/3/5 as textures and now as cubes `0`; as volumes still
  `8876086A`. The Oland's volume placement declines BC
  (`v9x_d3d_vi_create_volume`), as on the Oland.
- V9XGLP PASS, V9XGLIDP PASS, V9XR3DP COMPLETE, V9XWPRS PASS
  (`CounterHz=1193180`), V9XFBCMP PASS.

## 3DMark03

Started by the agent on the 16 bpp desktop: **no warnings at all**. It
went straight to its menu with all four game tests "Selected", CPU tests
2 of 2 and feature tests 5 of 5, then was closed from the menu. No timer
error.

The DXT warning, which step 5 left in place, went with this step. The
only DXT answer that changed is the cube's (NOTAVAILABLE to OK), so step
5's hypothesis holds: 3DMark03's "compressed textures" check needs DXT
cube support, which needs cubes claimed. This is inferred from the
before and after; 3DMark03's code was not read.

## Files

[`../probe/t630-carrizo-step6-46727ab3-2026-12-20/`](../probe/t630-carrizo-step6-46727ab3-2026-12-20/):
the release runner's output, V9XD9.TXT with Formats9, and 3DMark03's
warning-free start and menu.

## Not covered

- No 3DMark03 test was run: the 16 MiB heap (step 7b) comes first.
- DXT cube sampling is unmeasured on any GCN chip (`v9x_d3d_vi_create_cube`
  says so).
- Indexed draws (step 7).
