# Carrizo two texture stages: GFX8 counts a strided V#'s records in bytes

Date: 2026-12-19. Step 1 of
[ati-carrizo-dx9-3dmark03.md](../plans/ati-carrizo-dx9-3dmark03.md).
Machine: HP t630 W9QI1ED7, Radeon R7E `1002:9874`, desktop 1920x1080x16.
Before: [baseline](2026-12-19-t630-carrizo-dx9-baseline.md) (one stage,
T12 `SKIPPED-ONE-STAGE`).

## What changed

The Carrizo selects its own engine table (`V9X_D3D_SELECT_VI_CARRIZO`)
with `texture_stages` 2. Its two-unit draws run the Cezanne's TL2 vertex
shader (`si_shader.c`'s `_gfx9` programs), which reads unit 1's
coordinates through an IDXEN MUBUF load over a strided V#. Those words
are GCN 3's: LLVM's `gfx8_asm_mubuf.s` encodes `buffer_load_dwordx4
v[5:8], v0, s[8:11], s3 idxen offset:4095` as `E05C2FFF 03020500`, the
bytes `gfx9_asm_mubuf.s` gives. Mesa's `gfx8.json` puts
SQ_BUF_RSRC_WORD1's STRIDE and WORD3's DST_SEL, NUM_FORMAT and
DATA_FORMAT where SI has them. Mullins keeps the plain device.

## First run: df4e764b, boot 6

The release runner installed the ati package (9 of 9 files hash-matched)
and ran the probes. V9XD32 failed T12 at 32 and 16 bpp:

| Pixel | Expected | Read |
|---|---|---|
| T12ModulatePixel1 | `00008400` | `00004200` |
| T12ModulatePixel3 | `00848484` | `00424242` |
| T12AddPixel1 | `0084FF84` | `0042FF42` |
| T12AddPixel3 | `00FFFFFF` | `00FFFFFF` (saturated either way) |

`T12Ok=D5` of `FF`. Unit 0 was right everywhere. Unit 1's lightmap read
its dark left texel (`0x42`) across the whole quad, where the right half
is `0x84`. T13's two-unit form passed, but it samples that left texel on
purpose (`tu1 = tv1 = 0.25`), so it could not see this.

## Cause

`vi_3d.c` wrote the strided V#'s NUM_RECORDS in vertices, which is how
SI and GFX9 count it for IDXEN loads. GFX8 counts NUM_RECORDS in bytes
for VMEM loads unless SWIZZLE_ENABLE is set, whatever the stride. Mesa's
`si_make_buffer_descriptor` (radeonsi `si_state.c`) says so and
multiplies by the stride on GFX8 alone. With six records read as six
bytes, every vertex past the first was out of range and loaded 0, so
unit 1's (u, v) was (0, 0) at every vertex.

## Fix: 0a12f29d, boot 7

NUM_RECORDS is now vertices times the stride on GFX8, for both streams.
`test_si_gpu.c`'s GFX8 wide draw expects the byte count; it failed
before the change and passes after.

The same install route (9 of 9 hash-matched, `reset` 6 to 7), build
`0a12f29d-dirty`; the only dirt was the untracked probe folders of these
two runs:

- V9XD32 `Result=PASS`, `Failures=0` at 32 and 16 bpp. T12 `PASS`
  (`T12Ok=FF`, `T12Path=engine-two-unit`); T13's two-unit form `PASS`.
- T24 `SKIPPED-NO-D24S8` and T19 `SKIP-NO-PS`, as the plan's later steps
  expect.
- V9XGLP PASS, V9XGLIDP PASS, V9XR3DP COMPLETE, V9XWPRS PASS
  (0.72 / 0.24 ms), V9XFBCMP PASS.

## Files

- [`../probe/t630-carrizo-step1-df4e764b-2026-12-19/`](../probe/t630-carrizo-step1-df4e764b-2026-12-19/): the failing run.
- [`../probe/t630-carrizo-step1-0a12f29d-2026-12-19/`](../probe/t630-carrizo-step1-0a12f29d-2026-12-19/): the passing run.

## Not covered

- No game or 3DMark run with two stages.
- The wide and wide9 vertex shaders, which read through the same strided
  V#, are uploaded but not yet drawn on the Carrizo (step 2).
