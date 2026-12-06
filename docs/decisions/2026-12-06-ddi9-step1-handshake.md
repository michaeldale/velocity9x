# DDI 9 step 1: the 9x runtime asks for DDI 9, and takes the HAL away when told

Step 1 of [`../plans/directx9c-shader-model-3.md`](../plans/directx9c-shader-model-3.md),
on the i5-4570 (W9QI5A83) with the Radeon R7 250 (Oland XT, 1002:6610),
DirectX 9.0c (4.09.00.0904), desktop 1024x768x32. Builds `999f9205-dirty`
(the step 1 tree before it was committed). Evidence in
[`../probe/ddi9-step1-2026-12-06/`](../probe/ddi9-step1-2026-12-06/).

## What was built

- GetDriverInfo2 answers `GETD3DCAPS9` (D3DCAPS8's 53 fields and a DX9
  tail claiming one adapter and one render target), `GETDDIVERSION` (4),
  `GETEXTENDEDMODECOUNT` (0), `GETADAPTERGROUP` and `GETD3DQUERYCOUNT`,
  for an object whose runtime sent `DXVERSION` 900h or above, on an
  engine whose Direct3D ops set `ddi9` (the Oland's only). Not the engine
  cap bit the plan proposed: every `engine_caps` bit is taken and the ati
  16-bit image had 3 bytes of `_TEXT` left.
- The DP2 walker takes the DDI 9 records 71-96 (lengths host-tested,
  `tests\host\test_d3d_dp2_dx9.c`), and a DDI 9 context's sink handles
  each as DDI 8 did or not at all, counting them.
- V9XD9 (`tools\diag\d3d9_probe_win32.c`): a windowed Direct3D 9 HAL
  device with software vertex processing, every D3DCAPS9 field, one red
  triangle on a blue clear read back with LockRect.
- V9XD32 T17 dumps D3DCAPS9's 76 fields.

## Runs

| Boot | HAL | V9XD9 | V9XD32 |
|---|---|---|---|
| 342 | step 1 as built, query count 0 (whole ati set by `run-release-checks.ps1 -Machine oland`, 8 of 8 installed) | `CreateDeviceHr=8876086A` (D3DERR_NOTAVAILABLE), caps all 0 | PASS, but `T17D3D9HalCapsHr=8876086A` |
| 343 | as 342, `EVENT` claimed (count 1, `GETD3DQUERY` 0 = 8) | `8876086A` | not run |
| 344 | a variant that did not compile; the 343 HAL was reinstalled (same hash), nothing run | | |
| 345 | as 343, `GETDDIVERSION` declined | PASS (`Draw=PASS`, PS 1.1) | PASS, `T17D3D9HalCapsHr=0`, PS `FFFF0101`, T19 PASS |
| 346 | committed state: query count 0, `GETDDIVERSION` declined (`V9X_D3D_DDI9_VERSION_CLAIMED 0`) | PASS | PASS, T17 D3D9 `S_OK`, T19 PASS |

Every earlier Oland check read `T17D3D9HalCapsHr=0` with PS 1.1
(`docs/probe/0.58.0-`, `0.59.0-`, `1.3.0-release-checks-*/oland`), so
boot 342's 8876086A is this change's.

On boot 342 the six other probes (V9XD32 `/bpp16`, V9XGLP, V9XGLIDP,
V9XR3DP, V9XWPRS, V9XFBCMP) also passed or completed.

## The handshake, measured (`V9XD7.LOG`, boots 342-346)

One DirectX 9 round, in order:

1. `DXVERSION` with `902`.
2. `GETD3DCAPS9` with `dwExpectedSize` **130h = 304**: the struct size the
   spec computed (its question 8).
3. `GETDDIVERSION` with `dwDXVersion` **9**, as the SDK header's comment
   says (`DXVERSION` carries 902h, this carries 9).
4. `GETFORMATCOUNT`; in some rounds the twelve `GETFORMAT`s follow at
   once, in others only in the next round.
5. `GETD3DQUERYCOUNT` (`dwExpectedSize` 14h); with a count of 1,
   `GETD3DQUERY` index 0.

Then the round starts again from `DXVERSION`. `GETEXTENDEDMODECOUNT`,
`GETADAPTERGROUP` and `GETMULTISAMPLEQUALITYLEVELS` were never asked in
any run. No DDI 9 DP2 record arrived: no device was made while DDI 9 was
claimed.

With `GETDDIVERSION` declined (boots 345, 346), the runtime sends
`DXVERSION` `802` straight after it and asks the DDI 8 sequence, as it
did before step 1 when `GETD3DCAPS9` was declined (boot 111,
[`2026-10-29-haswell-ddi8-step2.md`](2026-10-29-haswell-ddi8-step2.md)).

## What this settles

- **Premise 1 of the plan, in part.** The Windows 98 DirectX 9.0c runtime
  does ask a 9x driver for DDI 9: D3DCAPS9 at the struct's full size, and
  the DDI version. Whether it will make a DDI 9 device is still open.
- **`GETDDIVERSION` decides the level.** Answered 4, the runtime holds the
  driver to something more and, short of it, offers no HAL at all.
  Declined, the driver is DX8-level and DX9 programs keep DDI 8. The
  spec's recalled "treated as DX8-level" is now measured.
- **The query count is not it.** Claiming `EVENT` (boot 343) changed
  nothing.

## What it does not settle

What the runtime requires of a DDI 9 driver beyond these answers. The
log shows the questions, not the runtime's verdict. Candidates, none
tested:

- D3DCAPS9 contents a DDI 9 driver must claim (a DevCaps2 bit, a minimum
  shader version, a DX9 cap the step 1 tail leaves 0);
- the format list read under DDI 9 rules (operations a DX9 driver must
  set on the display formats, such as `OFFSCREENPLAIN` or
  `CONVERT_TO_ARGB`);
- the `GETFORMATCOUNT` reserved word `900h`, which nothing here reads.

The direct way to the answer is the DirectX 9 debug runtime, which states
why it refuses a HAL, captured with a debug-output monitor; it is not
installed here. The other is the spec's fallback: a period 9x DX9
driver's GetDriverInfo2 handler. None is on this machine.

## State left

The 4570 runs the boot 346 HAL (the committed tree's `v9xhal.dll`,
hash-checked) over boot 342's ati set. DirectX 9 programs get DDI 8 as
before step 1; `V9XD7.LOG` records each DDI 9 round as `gdi2-dxversion
00000902 00000001`, `gdi2-caps9`, `gdi2-ddiversion 00000009 00000000`.
3DMark 2001 SE was not run: no DirectX 8 path changed beyond two
refactors (the target-handle helper and the program-list lookup), and
V9XD32 T1-T19 pass.
