# The RIVA 128ZX on the development build (63d9fb18): the same results as 1.1.0

Date: 2026-11-30
Machine: M-7V636C (Pentium II 333, Windows 98, STB Velocity 128 ZXV,
`12D2:0018`), remote help, 800x600x16 (5:5:5).
Build: 63d9fb18's `nvidia` package (main after the stencil merge, plus
RV280-only changes), installed by `run-release-checks.ps1 -Machine
riva128` (WININIT, `reset`, boot 83 to 84, the logon dialog cancelled,
8 of 8 files hash-checked). Probes from `2664cb32`. Evidence:
[`../probe/riva128-63d9fb18-2026-11-30/`](../probe/riva128-63d9fb18-2026-11-30/).

| Check | 63d9fb18 | 1.1.0 (2026-11-28) |
|---|---|---|
| V9XD32 `/bpp16` | FAIL: T21 | FAIL: T21 |
| V9XGLP | PASS | PASS |
| V9XGLIDP | FAIL: BlendHalf | FAIL: BlendHalf |
| V9XR3DP | COMPLETE | COMPLETE |
| V9XWPRS | PASS, 80.60 / 80.50 ms | PASS, 80.71 / 81.14 ms |
| V9XFBCMP | PASS | PASS |

The two new lines the runner flags are new tests, not changes: V9XD32's
T24 and V9XGLP's stencil scene skip because the NV3 has no stencil.
T21 (mip chains stop at 8x8; the chip rounds level offsets to 128
bytes) and BlendHalf (5:5:5) are the known failures.

Not explained, and not new: a windowed present takes about 80 ms here,
DirectDraw and OpenGL alike (max 88-92 ms over 40), in 1.0.0, 1.1.0
and this build. The other machines take 0.4-4 ms. No record says why.
