# Glide 2: a frame buffer lock in any format but 565 succeeds, and what is written never shows

Date: 2026-12-31. Measured in a copy of the 86Box guest `Win98SE-Fast-D3D` (`vbe`
package, drawn on the CPU), Windows 98 SE, boot 629, driver and `GLIDE2X.DLL` 1.14.0
build ba5882e89-dirty (`V9XHAL.DLL` CRC32 `A8B2FF77`), 640x480x16, dispbench 0210e34.
Source read at 7bb47a1b6; `src/glide` differs from that build only in where converted
texels are stored.

Status: open. The source says that other formats wait for a title that needs them, and that
the pipeline is not honoured; it had no record. No game is known to be wrong for it.

## Measured

13 of the 64 wrong cases of dispbench's 143 (textures, fog, frame buffer):

| # | Asked for | Result | Cases |
|---|---|---|---|
| 1 | a write lock in 555, 1555, 888, 8888, 565_DEPTH, 555_DEPTH or 1555_DEPTH | **success**, and nothing drawn | 11 |
| 2 | a write in 565 through the pixel pipeline, to be blended by `grLfbConstantAlpha` | written as it is, not blended | 1 |
| 3 | a write lock with its origin at the lower left | success, and counted from the upper left | 1 |

The witness is 3dfx's own `GLIDE2X.DLL` 2.61.00.0658 on 86Box's Voodoo3, in the same cases.
It draws all 11 of case 1 but one: 555 through the pipeline is opaque there, as is case 2.
86Box gives those two formats an alpha of 255 where the Voodoo3 specification has the
constant's, so those 2 rest on the manual and the specification. **It does the same as
Velocity9x in case 3**; the manual says otherwise, and whether 3dfx's DLL or 86Box ignores
the origin is not known. It may be right to leave 3 alone.

Right here: 565 and "any" locks, on the front and the back buffer. `grLfbWriteRegion` in 565
is right too, and refuses 5 cases in other formats, which the manual allows.

## Why the first matters most

A program may ask whether a format works, and the manual lets `grLfbLock` say no. This one
says yes. A game that has a second way takes the first and shows nothing, and the log line
is that of a lock that worked.

## Cause, by reading

`v9x_glide_lfb_lock` (`src/glide/glide_core.c`):

1. The device's buffer is handed out for reads and for 565 writes. Every other write gets
   the shadow memory and `V9X_GLIDE_TRUE`, and `v9x_glide_lfb_unlock` copies the shadow back
   only for a 5:5:5 buffer that it converted. (On a 5:5:5 buffer 555 and 1555 are direct;
   not run.)
2. `pipeline` is logged, no more. `grLfbConstantAlpha` is a stub.
3. `origin` is copied into the answer and not used.

Made before any engine, so other cards should do the same; only the CPU engine was run.
`GLIDE3X.DLL` was not run.

## Ideas, none tried

- Cheapest: answer `V9X_GLIDE_FALSE` for what would not be shown. A program that does not look
  at the answer would then write through the old pointer, so the structure should still name
  the shadow.
- Properly: convert the shadow at unlock, as is done for 5:5:5. The shadow must then start
  as the buffer is, or only what was written may be copied.
- The `*_DEPTH` formats have the colour in the **lower** half of the 32 bits. The Reference
  Manual says the upper; the Voodoo3 specification and 3dfx's DLL say the lower.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId <config> -Environment 86box -EndpointHost <guest> -Cases cases\GLIDE2.DBC -GrDll C:\V9XGL\GLIDE2X.DLL
./scripts/parse-cases.ps1 -Path '<run>\DBGR.JNL' -Coverage
```

Evidence: dispbench `docs/results/vm-w98se-fast-d3d-v9x/20261231-110953` (this driver) and
`docs/results/vm-w98se-voodoo3-3dfx/20261231-110952` (3dfx's); `DBGR.JNL.SUMMARY.TXT` lists
every case by its mistake. What the cases are is in its `docs/GLIDE-3DCIF.md`, step G2.
