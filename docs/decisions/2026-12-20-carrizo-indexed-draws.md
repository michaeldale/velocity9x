# Carrizo indexed draws: T9 and T13 go through the engine and pass

Date: 2026-12-20. Step 7 of
[ati-carrizo-dx9-3dmark03.md](../plans/ati-carrizo-dx9-3dmark03.md).
Machine: HP t630 W9QI1ED7, Radeon R7E `1002:9874`, desktop 1920x1080x16.
Before: [step 6](2026-12-20-carrizo-cubes-volumes-ps30.md) (T9 and T13's
indexed form on `core-list`).

## What changed

- The Carrizo's ops take `v9x_d3d_vi_draw_indexed`, and its limits take
  the Oland's 8192-vertex pool and two-unit indexed draws.
- `v9x_d3d_vi_draw_indexed` admits GFX8 beside GFX6 and GFX9. Mullins
  stays out: there are no GCN 2 words for the two-unit vertex shader.
- `vi_3d.c` already gives a stream that is neither GFX6 nor GFX9 the
  INDEX_TYPE packet that radeonsi emits on GFX6-8, then DRAW_INDEX_2.
  `test_vi_3d.c`'s `test_tl_indexed` pins that default stream.
- One unit reads the pool through the FLAT TL vertex shader by vertex
  index, as the Cezanne does.
- Two units read unit 1 through the strided V#, whose NUM_RECORDS step 1
  made bytes on GFX8.

## Run: e6fbc593, boot 14

Clean build, installed by the release runner (9 of 9 files, `reset` 13
to 14).

| V9XD32 row, 32 and 16 bpp | Step 6 (boot 13) | Boot 14 |
|---|---|---|
| T9 path (indexed cull) | `core-list` | **`engine-indexed`**, 3 engine calls, `T9Ok=F` |
| T13 indexed form | `core-list` | **`engine-indexed`**, 48 engine calls, PASS |
| T13 strip form | `core-list` | `core-list` |
| T13 two-unit form | `engine-two-unit` | `engine-two-unit` (not indexed) |

- V9XD32 `Result=PASS` at both depths; T12 `FF`, T19 PASS, T24 PASS.
- V9XD9 `Result=PASS`, 154 PASS rows, PS 3.0, as at step 6.
- V9XGLP PASS, V9XGLIDP PASS, V9XR3DP COMPLETE, V9XWPRS PASS, V9XFBCMP
  PASS.

## Not covered

- A two-unit indexed draw: no V9XD32 row makes one, so the path that
  reads unit 1 through the V# by index has not run on GFX8.
- The plan's 3DMark 2001 SE gate: 3DMark 2001 SE is not installed on the
  t630. 3DMark03 (step 8) will draw indexed geometry.
- Mullins (M-JJN1ZZ) is unchanged and unrun.

## Files

[`../probe/t630-carrizo-step7-e6fbc593-2026-12-20/`](../probe/t630-carrizo-step7-e6fbc593-2026-12-20/):
the release runner's output and V9XD9.TXT.
