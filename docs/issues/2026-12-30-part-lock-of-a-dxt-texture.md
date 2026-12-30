# DirectX 9: a Lock of part of a DXT texture succeeds and answers an address outside it

Date: 2026-12-30. Measured on the GMA 950 netbook (W9QI2BE2), Windows 98 SE,
boot 547, driver 1.14.0 unreleased (`V9XHAL.DLL` CRC32 `ECDF87D4`), 640x480 at
16 bits, dispbench 9006a01.

Status: open. Cause not found. No fix tried.

## Measured

A dynamic 64x64 texture is locked whole, filled and drawn, all rightly. Then
`LockRect` with a rectangle, (16, 16) to its middle:

| Format | Whole texture at | Part answered at |
|---|---|---|
| DXT1 | 84626000h | 7A100250h |
| DXT1, seven levels | 84628000h | 7A1024C8h |
| DXT5 | 8462A000h | 7A1058CCh |

The answer is success and the pitch is right (128, 128, 256). The address cannot be
written: dispbench's first version did, and died of it. 3 of 3 cases. The other 7
part Locks, in 16 and 32-bit formats, are right: pitch times top plus left.

## Where to look

`v9x_lock_body` (`src/display32/ddhal_core.c`) waits for the engine and answers
`DDHAL_DRIVER_NOTHANDLED`: "DDRAW still computes and returns the actual surface
pointer". It has the rectangle (`rArea`) and could answer DXT itself, in rows of
blocks: `fpVidMem + top / 4 * lPitch + left / 4 * block bytes`. Whether Windows 98's
runtime expects that of a driver, or what it computed here, was not looked into.
By reading, no engine handles it, but only this PC was measured.

No game is known to show it.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId w9qi2be2-gma950-v9x -Environment metal -EndpointHost <guest> -Tools DB3D8 -Db3dDepths 16 -Cases cases\C5.DBC
```

Fixed means no refusal 800703E6 with `upload=LOCK-PART`.

Evidence: dispbench `docs/results/w9qi2be2-gma950-v9x`, run `20261230-145557`, the `.JNL`
files. The addresses are from a copy of dispbench made to
print them, and not kept there.
