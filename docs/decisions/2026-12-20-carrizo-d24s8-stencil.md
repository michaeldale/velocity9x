# Carrizo D24S8 stencil: T24 and Stencil9 pass; the 16 MiB heap is next in line

Date: 2026-12-20. Step 4 of
[ati-carrizo-dx9-3dmark03.md](../plans/ati-carrizo-dx9-3dmark03.md).
Machine: HP t630 W9QI1ED7, Radeon R7E `1002:9874`, desktop 1920x1080x16.
Before: [step 3](2026-12-20-carrizo-framebuffer-alpha.md) (T24
`SKIPPED-NO-D24S8`, Stencil9 `SKIP-NOT-CLAIMED`).

## What changed

The Carrizo's limits claim `stencil_bits` 8 and
`V9X_D3D_DX9_STENCIL` (two-sided). The D24S8's plane sits beside the Z24
at `V9X_D3D_VI_STENCIL_OFFSET`, as on the Oland.

The plan asked which tile index the stencil gets on GFX8. `vi_3d.c`'s
GFX6-8 depth block writes DB_STENCIL_INFO as STENCIL_8 with the depth's
own TILE_MODE_INDEX. On the Carrizo that is GB_TILE_MODE5 of our table,
ARRAY_1D_TILED_THIN1 with depth micro-tiling. On the Oland it is mode 4,
also 1D thin with depth micro-tiling. Same layout, different index, and
no code change was needed.

## Run: 4d757105, boot 11

Clean build, installed by the release runner (9 of 9 files, `reset` 10
to 11).

- V9XD32 `Result=PASS` at 32 and 16 bpp. **T24 PASS** at both depths
  (`T24StencilCaps=FF`; masks A-D inside and outside as expected, cells
  `00FFFFFF` and `00800000`). T19 PASS, T12 `FF`.
- V9XD9 **`Result=PASS`**, 137 PASS rows, no FAIL. **Stencil9 PASS**:
  replace, every increment, decrement, wrap and saturate op, invert,
  zero, negative reference, two-sided (cull 6 and 4), the stencil-only,
  stencil and Z clears, and the pixel-shader draw.
  `PixelShaderVersion` stays `FFFF0200`: volumes are still unclaimed.
- V9XGLP PASS, V9XGLIDP PASS, V9XR3DP COMPLETE, V9XWPRS PASS
  (`CounterHz=1193180`), V9XFBCMP PASS.
- 3DMark03 warns of cubes and DXT only, then "cannot run any game test".
  The stencil warning is gone. It reached its menu and was closed from
  it; no timer error.

## PoolZ9: out of video memory

V9XD9's PoolZ9 is a full-screen 1920x1080 X8R8G8B8 device with one back
buffer and D24S8, the arrangement 3DMark03 asks for (about 27 MB). Its
`CreateDeviceHr` went from `8876086A` (NOTAVAILABLE: no D24S8 offered)
to **`8876017C` (OUTOFVIDEOMEMORY)**. V9XD32 reports
`AvailableTextureMem` 12 MiB. The Carrizo row in
`packaging\families\ati\family.psd1` maps the family's 16 MiB
(`VideoMemoryBytes = 16777216`), and the heap is clamped to it. The
Cezanne had the same limit until 4ac88433 mapped its carve-out (GTA San
Andreas quit at 16 MiB). 3DMark03's game tests will not fit in 16 MiB
either, so the plan gains a video memory step before 3DMark03. The
t630's carve-out size has not been read.

## Files

[`../probe/t630-carrizo-step4-4d757105-2026-12-20/`](../probe/t630-carrizo-step4-4d757105-2026-12-20/):
the release runner's output, V9XD9.TXT, and the 3DMark03 warnings.

## Not covered

- Stencil in a game or in 3DMark03.
- The worktree's `releases/0.52.0/velocity9x-0.52.0-s3.zip` went missing
  again during run-checks (second time). It was restored before the
  commit and the build, so this build is clean. The cause is still not
  known.
- Mullins (M-JJN1ZZ) is unchanged and unrun.
