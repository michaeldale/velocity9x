# DDI 9 step 1: four things the 9x runtime requires, found by its debug build

Supersedes the open question of
[`2026-12-06-ddi9-step1-handshake.md`](2026-12-06-ddi9-step1-handshake.md).
Step 1 of [`../plans/directx9c-shader-model-3.md`](../plans/directx9c-shader-model-3.md),
on the i5-4570 (W9QI5A83), Radeon R7 250 (Oland XT, 1002:6610),
DirectX 9.0c, desktop 1024x768x32. Builds `daceb99d-dirty` (the tree
before this record was committed). Evidence in
[`../probe/ddi9-step1-requirements-2026-12-06/`](../probe/ddi9-step1-requirements-2026-12-06/).

## How

- **The debug runtime.** From the DirectX 9.0c SDK, Summer 2004
  (`dxsdk_sum2004.exe`, archive.org's copy of the Microsoft file, 239,008,008
  bytes, SHA1 `73d875b9…45c661` as archive.org lists it, Authenticode valid,
  Microsoft Corporation). The SDK was not installed. `Developer
  Runtime\Win9x\d3d9d.dll` was extracted on the host and copied to
  `C:\WINDOWS\SYSTEM\D3D9D.DLL`. The retail `D3D9.DLL` loads it when
  `HKLM\Software\Microsoft\Direct3D\LoadDebugRuntime` is 1 (the value
  already existed, 0). Its print level is `[Direct3D] debug=5` in WIN.INI:
  `d3d9d.dll` imports `GetProfileIntA` and holds the strings `Direct3D`
  and `debug`.
- **V9XODS** (`tools\diag\ods_capture_win32.c`, committed `daceb99d`). It
  runs V9XD9 as its debugger and keeps the runtime's `OutputDebugString`
  text, which on Windows 9x reaches only an attached debugger.
- **Measurement HALs** claiming `GETDDIVERSION` 4 were swapped in alone by
  WININIT rename and `reset`, each hash-checked.

## What the runtime said, one requirement at a time

| Boot | HAL | The debug runtime | V9XD9 |
|---|---|---|---|
| 347 | step 1 as committed, version 4 claimed | `****Direct3D DRIVER DISABLING ERROR****: DX9 Driver did not set D3DDEVCAPS2_STREAMOFFSET!` | NOTAVAILABLE |
| 348 | + `DevCaps2` STREAMOFFSET | `HAL Disabled: DX9 Device must support dynamic textures and support at least 1 NumSimultaneousRTs` (one target was claimed) | NOTAVAILABLE |
| 349 | + `Caps2` DYNAMICTEXTURES | `HAL Disabled: DX9 Device has to support Scissor test` | NOTAVAILABLE |
| 350 | + `RasterCaps` SCISSORTEST, the scissor drawn | `HalDevice Driver Style 8`; device made, draw `S_OK`. Then, at the back buffer's lock, `ASSERTION FAILED! … ddidx8.cpp Line 2046: pCmd->dwTotalSize >= sizeof( D3DHAL_DP2RESPONSE )` 99,925 times; V9XD9 killed after 300 s | hung |
| 351 | + vertex declarations read, each DrawPrimitives2 call logged | the same assertion. The one DrawPrimitives2 call: command offset 0, length 83Ch, 15 records, answered `DD_OK` with `dwErrorOffset` 83Ch | hung |
| 352 | + `dwErrorOffset = dwCommandOffset` on success | no error or warning | **PASS**: draw and scissor right |
| 353 | the whole ati package by `run-release-checks.ps1 -Machine oland`, retail runtime (`LoadDebugRuntime` back to 0) | — | **PASS** |

Boot 350 also showed the runtime sends a declaration, not an FVF, with
software vertex processing: `CREATEVERTEXSHADERDECL` handle 3 with two
elements (POSITIONT FLOAT4 at 0, COLOR D3DCOLOR at 16, V9XD9's
`SetFVF(XYZRHW | DIFFUSE)`), then `SETVERTEXSHADERDECL` 3 with bit 0
set. Read as FVF 44h from boot 351 on (`v9x_dp2_decl_fvf`).

## Findings

1. **A DDI 9 driver must claim `D3DDEVCAPS2_STREAMOFFSET`,
   `D3DCAPS2_DYNAMICTEXTURES` and `D3DPRASTERCAPS_SCISSORTEST`.** Without
   any of them the 9x DirectX 9.0c runtime offers no HAL device at all.
   It does not fall back to DDI 8 in that case. In this driver:
   - the stream offset is applied to every DDI 9 draw;
   - every texture is CPU-lockable;
   - the scissor rectangle is intersected with the viewport clip the core
     applies for every engine (`v9x_d3d_viewport_rect`).
2. **At DDI 9 the runtime reads `[dwCommandOffset, dwErrorOffset)` back
   as `D3DHAL_DP2RESPONSE` records** after each DrawPrimitives2 call.
   - A call that consumed everything and wrote no response returns an
     empty span.
   - At DDI 8 the same `dwErrorOffset` (the end of the commands) was
     correct, and still is.
   - This answers the spec's question 7 (where `RESPONSEQUERY` goes) by
     inference, not by document: over the command buffer, ending at
     `dwErrorOffset`.
3. **"HalDevice Driver Style 8"**: the runtime keeps calling a DDI 9
   driver through its DDI 8 code (`ddidx8.cpp`).
4. **Answered, not asked:** `GETEXTENDEDMODECOUNT`, `GETADAPTERGROUP` and
   `GETMULTISAMPLEQUALITYLEVELS` were never asked in any run.

## The gate (boot 353, retail runtime)

- V9XD32 default: T1-T19 pass, `Failures=0`. T17's D3D9 read is `S_OK`
  with PS 1.1, `MaxStreams` 1, RasterCaps `01000190` (scissor in), and
  `DevCaps2` `00000011`: our STREAMOFFSET, plus
  `CAN_STRETCHRECT_FROM_TEXTURES`, which the runtime sets itself.
- V9XD32 `/bpp16`, V9XGLP, V9XGLIDP, V9XR3DP, V9XWPRS and V9XFBCMP
  pass or complete.
- V9XD9: device, the red triangle (`Inside FFFF0000`, `Outside FF0000FF`),
  and the scissor row (red inside (16,16)-(48,48), blue at both corners).
- Not run: 3DMark 2001 SE. It is a DirectX 8 program, which `DXVERSION`
  802 keeps at DDI 8. The DX8 path changed only by refactors (the target
  and program-list helpers, a static context copy in DrawPrimitives, the
  viewport rectangle's rewrite with no scissor), and V9XD32's DDI 5-8
  tests pass. No DirectX 9 title beyond V9XD9 has run.

## State left

- The 4570 runs boot 353's ati set.
- `C:\WINDOWS\SYSTEM\D3D9D.DLL` and WIN.INI `[Direct3D] debug=5` are left
  in place, inert while `LoadDebugRuntime` is 0. Setting it to 1 brings
  the debug runtime back.
- The original WIN.INI was kept off the machine, in the session scratch.
- The SDK installer was never run, so no licence was clicked through.
