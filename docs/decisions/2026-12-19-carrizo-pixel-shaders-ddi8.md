# Carrizo pixel shaders and DDI 8: V9XD9 PASS at PS 2.0

Date: 2026-12-19. Step 2 of
[ati-carrizo-dx9-3dmark03.md](../plans/ati-carrizo-dx9-3dmark03.md).
Machine: HP t630 W9QI1ED7, Radeon R7E `1002:9874`, desktop 1920x1080x16.
Before: [step 1](2026-12-19-carrizo-two-stages-gfx8-num-records.md)
(two stages; T19 `SKIP-NO-PS`, V9XD9 no device in the
[baseline](2026-12-19-t630-carrizo-dx9-baseline.md)).

## What changed

- `carrizo_hw16.c` stamps `V9X_DD_ENGINE_CAP_D3D_DDI8` beside
  `V9X_DD_ENGINE_CAP_D3D`, as `oland_engine16.c` does.
- The Carrizo's engine ops take the Oland's `draw_shader`,
  `draw_shader9`, `ddi9` and `texture_level`. Not `texture_write_cells`
  (DXT, step 5) or `draw_indexed` (step 7).
- The Carrizo's limits claim the DirectX 9 blend, bias, sampler, size
  and point features, and the PS30 lowering bit. Stencil and volumes are
  not claimed (steps 4 and 6), so `V9X_D3D_DX9_PS30_LIST` is not whole
  and the core claims PS 2.0 to Direct3D 9 (1.1 to Direct3D 8).
  `cube_textures_off` is 1 until step 6; DXT, alpha targets and L16 stay
  0.

The built pixel shaders run as built: they are GCN 3 words, and only the
Oland rewrites them (`v9x_si_shader_from_vi`). `vi_ps20.c`'s
`desc->gfx9` is 0 on GFX8, so ps_3_0's `v#[aL]` takes the
`v_movrels_b32` form, which GCN 3 has. The wide and wide9 vertex shaders
are step 1's `_gfx9` programs (`vi_cp.c`).

## First run: af90f6e0, boot 8

Installed by the release runner (9 of 9 files, `reset` 7 to 8). The
build is `af90f6e0-dirty`: the only dirt was
`releases/0.52.0/velocity9x-0.52.0-s3.zip`, which went missing from the
worktree during `build-all-packages.ps1`. No script under `scripts/`
removes it, and the second build did not, so the cause is not known. The
built code is the commit.

- V9XD32 `Result=PASS` at 32 and 16 bpp. T19 `PASS`
  (`T19PixelShaderVersion=FFFF0101`; push, four textures, kill, bem, fog
  and normal rows all with 0 mismatches). T12 `FF` and the two-unit T13
  still pass. T24 `SKIPPED-NO-D24S8`, T18 `NO-TNL-DEVICE`.
- V9XD9 created its device (`CreateDeviceHr=0`, `PixelShaderVersion`
  `FFFF0200`). `Result=FAIL` on one row: **TexAlpha9Decal** read
  `FF00FC00`, the vertex's green.

That is the Cezanne's boot 224 failure
([record](2026-12-19-cezanne-dx9-device-first-run.md), "Boot 227"):
without `color_input` the core binds no texture for a stage whose colour
leaves the texture out, and the quad blends at the vertex's alpha. The
built PS op `V9X_VI_PS_INPUT` is not GFX9-gated (`vi_shader.c`,
`d3d_vi_map.c`), so the Carrizo's limits now claim `color_input`.

## Second run: b76ec6b5, boot 9

Clean build, the same route (`reset` 8 to 9).

- V9XD9 **`Result=PASS`**, 116 PASS rows, no FAIL. `TexAlpha9DecalPixel`
  `FF308860`, the Cezanne's value. Ps20, Ps14, Ps13, Blend9 (PS and
  fixed function), TexAlpha9, Depth, Bias9 (D16 and D24), Sampler9,
  Size9, Point9, Clip9, Line9, Mip9, Npot9, Contexts and Vs20Outputs all
  pass.
- Not claimed and skipped: Stencil9, Volume9, the eight Sm3 rows,
  Alpha9; PoolZ9 `SKIP-NO-DEVICE` (its D24S8 device,
  `CreateDeviceHr=8876086A`).
- V9XD32 `Result=PASS` at 32 and 16 bpp, T19 `PASS`, as on boot 8.
- V9XGLP PASS, V9XGLIDP PASS, V9XR3DP COMPLETE, V9XWPRS PASS (DirectDraw
  presents 0.73 ms avg, GL swaps 0.22 ms), V9XFBCMP PASS.

## The timer

V9XWPRS's `CounterHz` (QueryPerformanceFrequency) was 1193180 on boots 7,
8 and 9, the value the R7 250 read on its "Timer hardware not found"
boot. So that value does not decide the warning. 3DMark03 was not run
this step.

## Files

- [`../probe/t630-carrizo-step2-af90f6e0-2026-12-19/`](../probe/t630-carrizo-step2-af90f6e0-2026-12-19/): boot 8, V9XD9 with the TexAlpha9Decal failure.
- [`../probe/t630-carrizo-step2-b76ec6b5-2026-12-19/`](../probe/t630-carrizo-step2-b76ec6b5-2026-12-19/): boot 9, all passing.

## Not covered

- PS 3.0: the lowering is in place, but it is not claimed until steps 4
  and 6, so the Sm3 rows have not run on GFX8.
- No game or 3DMark run with pixel shaders.
- Mullins (M-JJN1ZZ) is unchanged and unrun.
